#include "rules_help.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <type_traits>
#include <variant>

#include "core/dice/modifiers.hpp"
#include "core/geometry/units.hpp"
#include "core/model/dice_expr.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/state/mission_pack.hpp"
#include "datasheet_view.hpp"

namespace wh40k::client {

namespace {

namespace ab = core::ability;

std::string inches(float mm) {
    const float in = core::mm_to_inches(mm);
    const float rounded = std::round(in);
    char buf[32];
    if (std::fabs(in - rounded) < 0.05f) {
        std::snprintf(buf, sizeof(buf), "%d\"", static_cast<int>(rounded));
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f\"", static_cast<double>(in));
    }
    return buf;
}

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return out;
}

std::string attacks(int n) { return "+" + std::to_string(n) + (n == 1 ? " attack" : " attacks"); }

std::string models(std::size_t n) { return std::to_string(n) + (n == 1 ? " model" : " models"); }

}  // namespace

HelpEntry unit_ability_help(const core::UnitAbility& ability) {
    namespace ua = core::unit_ability;
    HelpEntry h;
    h.title = core::to_string(ability);
    h.rule = std::string(core::rule_number(ability));
    std::visit(
        [&h](const auto& a) {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, ua::DeadlyDemise>) {
                h.summary = "Each time a model with it is destroyed, roll a D6: on a 6 every unit within 6\" suffers " +
                            core::to_string(a.x) + " mortal wounds" +
                            (a.x.is_fixed() ? std::string{} : std::string{" (rolled for each unit)"}) +
                            ", friend and foe alike. A model destroyed by an attack rolls once the attacking unit's "
                            "attacks are resolved. Some army rules make it happen on a lower roll.";
                h.in_this_game = true;  // M104 (D-106)
            } else if constexpr (std::is_same_v<T, ua::DeepStrike>) {
                h.summary = "When the unit arrives from Strategic Reserves (an ingress move, 20.04), if every model has "
                            "it, it can be set up anywhere on the battlefield more than 8\" horizontally from every "
                            "enemy unit, even within the opponent's deployment zone.";
                h.in_this_game = true;  // M110 (D-112)
            } else if constexpr (std::is_same_v<T, ua::FeelNoPain>) {
                h.summary = "Each time a model with it would lose a wound, roll a D6: on a " + std::to_string(a.x) +
                            "+ that wound is not lost (normal damage and mortal wounds alike).";
                if (a.restricted()) {
                    // D-144 follow-up: a restriction of 24.12 from the datasheet's own text.
                    std::string what = a.against_mortal_wounds ? "mortal wounds" : "";
                    if (a.against_mortal_wounds && a.against_psychic_attacks) what += " and ";
                    if (a.against_psychic_attacks) what += "psychic attacks ([PSYCHIC] weapons)";
                    h.summary = "Each time a model with it would lose a wound to " + what + ", roll a D6: on a " +
                                std::to_string(a.x) + "+ that wound is not lost. Other wounds are lost as usual.";
                }
                h.in_this_game = true;  // M104 (D-106)
            } else if constexpr (std::is_same_v<T, ua::FightsFirst>) {
                h.summary = "While every model in the unit has it, the unit fights in the Fights First step of the Fight "
                            "phase (12.04), as a unit that charged does.";
                h.in_this_game = true;  // M105 (D-107)
            } else if constexpr (std::is_same_v<T, ua::FiringDeck>) {
                h.summary = "In your Shooting phase, each time this TRANSPORT is selected to shoot with units "
                            "embarked within it, up to " + std::to_string(a.x) +
                            " of their models (whose units haven't shot this phase) each lend it one ranged weapon "
                            "(not [ONE SHOT]) for its attacks; the units embarked within it then can't shoot until "
                            "the end of the turn.";
                h.in_this_game = true;  // M111 (D-113)
            } else if constexpr (std::is_same_v<T, ua::Hover>) {
                h.summary = "Each time the unit takes to the skies (21.03), it doesn't subtract 2\" from its maximum "
                            "distance.";
                h.in_this_game = true;  // M113 (D-115)
            } else if constexpr (std::is_same_v<T, ua::Infiltrators>) {
                h.summary = "When the armies are set up by hand, it can be set up anywhere on the battlefield more "
                            "than 8\" horizontally from the enemy's deployment zone and every enemy unit, as well as "
                            "wholly within its own deployment zone.";
                h.in_this_game = true;  // M106 (D-108)
            } else if constexpr (std::is_same_v<T, ua::Leader>) {
                h.summary = "Before the battle (in the army builder or the scenario) it can be attached to one bodyguard "
                            "unit its datasheet lists, forming one attached unit with it (19.01): the bodyguard's "
                            "models take attacks first (its CHARACTER models' groups come last, 05.03) and its T is "
                            "used (19.02); each model keeps its own keywords and abilities (19.03, 19.04). Each "
                            "bodyguard unit can have one leader and one support unit (a datasheet's own rule can allow "
                            "two leaders).";
                h.in_this_game = true;  // M107 (D-109)
            } else if constexpr (std::is_same_v<T, ua::LoneOperative>) {
                // M107 (D-109): an attached unit has it while every model in it has it (the app's 24.24.01).
                h.summary = "Unless part of an attached unit (then only while every model in it has it), it is not "
                            "visible to enemy models more than " +
                            std::to_string(std::clamp(a.distance_in(), core::kLoneOperativeMinInches,
                                                      core::kLoneOperativeMaxInches)) +
                            "\" away, and [INDIRECT FIRE] weapons can target it only from within that distance.";
                h.in_this_game = true;  // M105 (D-107)
            } else if constexpr (std::is_same_v<T, ua::Scouts>) {
                h.summary = "Before the battle, in the Resolve Pre-battle Abilities step, a unit wholly within its "
                            "deployment zone can make a scout move of up to " + std::to_string(a.x_in) +
                            "\", ending more than 8\" from every enemy unit (24.32); the players alternate, the one "
                            "taking the first turn first. A unit in Strategic Reserves can instead be set up anywhere "
                            "wholly within its deployment zone then (24.31).";
                h.in_this_game = true;  // M106 (D-108)
            } else if constexpr (std::is_same_v<T, ua::Stealth>) {
                h.summary = "Each time a ranged attack targets the unit, it has the benefit of cover (13.08): the "
                            "attack's BS is worsened by 1, terrain or not (not against [IGNORES COVER]).";
                h.in_this_game = true;  // M105 (D-107)
            } else if constexpr (std::is_same_v<T, ua::Support>) {
                h.summary = "Before the battle it can be attached to one bodyguard unit its datasheet lists, as a Leader "
                            "can (19.01), forming one attached unit with it; a support unit in an army list must be "
                            "attached (25.04). Each bodyguard unit can have one leader and one support unit (a "
                            "datasheet's own rule can allow two leaders).";
                h.in_this_game = true;  // M107 (D-109)
            } else if constexpr (std::is_same_v<T, ua::SuperHeavyWalker>) {
                h.summary = "In a Normal, Advance or Fall Back move its models move through models (not TITANIC ones) "
                            "and through terrain features 4\" or less in height (still not ending on one). Before such "
                            "a move it can gain MOBILE until the move ends, which lets it through dense terrain "
                            "features too (13.06); then a D6 when the move ends: on a 1 the unit is battle-shocked.";
                h.in_this_game = true;  // M115 (D-117)
            } else if constexpr (std::is_same_v<T, ua::Damaged>) {
                h.summary = "While a model has " + std::to_string(a.x) +
                            " or fewer wounds left, its attacks have -1 to hit (the app's 24.39), ranged and melee "
                            "([PSYCHIC] weapons ignore it).";
                h.in_this_game = true;  // M117 (D-119)
            } else if constexpr (std::is_same_v<T, ua::Unknown>) {
                h.summary = "A core ability (" + a.ability + ") whose number this game can't read.";
            } else {
                static_assert(sizeof(T) == 0, "unhandled UnitAbility alternative");
            }
        },
        ability);
    if (!h.in_this_game) h.summary += " Not applied in this game yet.";
    return h;
}

HelpEntry weapon_ability_help(const core::WeaponAbility& ability) {
    HelpEntry h;
    h.title = weapon_ability_label(ability);
    std::visit(
        [&h](const auto& a) {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, ab::Assault>) {
                h.summary = "Can be fired after the unit Advanced (Assault shooting: only [ASSAULT] weapons fire).";
                h.rule = "24.04";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Heavy>) {
                h.summary = "+1 to hit in your Shooting phase if the unit is not engaged and no model in it has "
                            "moved more than 3\" this turn.";
                h.rule = "24.16";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::CloseQuarters>) {
                h.summary = "Can be fired while the unit is engaged, at enemy units it is engaged with "
                            "(Close-quarters shooting). Otherwise a model fires either these weapons or its "
                            "other ranged weapons, not both. [PISTOL] is the same ability.";
                h.rule = "24.07";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::RapidFire>) {
                h.summary = "+" + std::to_string(a.x) + (a.x == 1 ? " attack" : " attacks") +
                            " when the target is within half the weapon's range.";
                if (a.random) {  // M102 (D-104)
                    h.summary = "+" + core::to_string(*a.random) + " attacks when the target is within half the "
                                "weapon's range: rolled for each model's weapon with its attack dice, after a random A "
                                "(D-104).";
                }
                h.rule = "24.30";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Blast>) {
                h.summary = "+" + std::to_string(a.x) + (a.x == 1 ? " attack" : " attacks") +
                            " for every 5 models in the target unit (rounding down).";
                h.rule = "24.05";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::TwinLinked>) {
                h.summary = "You can re-roll the wound roll. After the wound rolls, if any of them failed, the "
                            "attacker picks which to re-roll (failed or not, or none); each is re-rolled once, "
                            "before modifiers.";
                h.rule = "24.38";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Torrent>) {
                h.summary = "Hits automatically: no hit roll is made.";
                h.rule = "24.37";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Hazardous>) {
                h.summary = "After the unit has made all of its attacks, it makes a hazard roll for each [HAZARDOUS] "
                            "weapon it used: each 1-2 is a mortal wound on the unit (3 if every model in it is a "
                            "MONSTER or VEHICLE), and its player picks the models that take them.";
                h.rule = "24.15";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::DevastatingWounds>) {
                h.summary = "A critical wound (an unmodified 6 to wound, or lower with [ANTI]) makes no save roll: it "
                            "inflicts mortal wounds equal to the weapon's Damage on one model, after the attack's "
                            "other damage. The target's player picks the model; mortal wounds it has no wounds left "
                            "for are lost.";
                h.rule = "24.10";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Anti>) {
                h.summary = "Against a target unit " + std::string(a.non ? "without" : "with") +
                            " the keyword, an unmodified wound roll of " + std::to_string(a.threshold) +
                            "+ is a critical wound: it wounds whatever the Strength and Toughness.";
                h.rule = "24.03";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Melta>) {
                h.summary = "+" + std::to_string(a.x) + " Damage when the target is within half the weapon's range.";
                h.rule = "24.25";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Lance>) {
                h.summary = "+1 to wound if the unit made a charge move this turn.";
                h.rule = "24.21";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::LethalHits>) {
                h.summary = "Each critical hit (an unmodified 6 to hit) wounds automatically: no wound roll is made for "
                            "it, and it is not a critical wound. With [DEVASTATING WOUNDS] too, the attacker chooses "
                            "how many critical hits wound automatically; the rest roll to wound (D-104).";
                h.rule = "24.23";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Psychic>) {
                h.summary = "A psychic attack. Modifiers that worsen its BS or WS or its hit roll are ignored (cover, "
                            "the -1s for close-quarters shooting and engaged MONSTERS and VEHICLES); those that "
                            "improve it still apply.";
                h.rule = "24.29";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Cleave>) {
                h.summary = "+" + std::to_string(a.x) + (a.x == 1 ? " attack" : " attacks") +
                            " for every 5 models in the target unit (rounding down), if all of the weapon's attacks "
                            "are made against one target.";
                h.rule = "24.06";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::OneShot>) {
                h.summary = "The weapon can be selected to make attacks with once per battle.";
                h.rule = "24.26";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::IndirectFire>) {
                h.summary = "The unit can shoot using Indirect shooting: this weapon can then target units its model "
                            "can't see, at a cost (the target has cover, hit rolls of 1-5 fail, or 1-3 if the unit "
                            "remained stationary and a friendly unit can see the target; no hit re-rolls).";
                h.rule = "24.19";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::PlasmaWarhead>) {  // M210 (D-240)
                h.summary = "Only in your Shooting phase, when the bearer remained stationary this turn and did not place "
                            "or move its Deathstrike Target marker this phase. No target is selected: the attacks are "
                            "resolved against each unit, friend or foe, within 6\" of the marker's centre, with a new "
                            "roll for the number of attacks each time.";
                h.rule = "D-240";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Harpooned>) {  // M166 (D-172)
                h.summary = "When this unit declares a charge, if an enemy MONSTER or VEHICLE unit within 12\" was hit "
                            "by an attack made by this weapon this turn, the unit can use it: +2 to its charge roll, "
                            "and the charge move must end engaged with that unit.";
                h.rule = "D-172";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::Precision>) {
                h.summary = "When these attacks wound a unit with a CHARACTER model that an attacking model can see, "
                            "the attacker can select that CHARACTER's group: the attacks are allocated to it first.";
                h.rule = "24.28";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::SustainedHits>) {
                h.summary = "Each critical hit (an unmodified 6 to hit) scores " + std::to_string(a.x) +
                            (a.x == 1 ? " extra hit" : " extra hits") + " on the target. The extra hits are not "
                            "critical hits.";
                if (a.random) {  // M102 (D-104)
                    h.summary = "Each critical hit (an unmodified 6 to hit) scores " + core::to_string(*a.random) +
                                " extra hits on the target, rolled for each critical hit once the hit rolls stand "
                                "(D-104). The extra hits are not critical hits.";
                }
                h.rule = "24.36";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::ExtraAttacks>) {
                h.summary = "The model fights with this weapon in addition to one of its other melee weapons: it "
                            "must select all of its [EXTRA ATTACKS] weapons and one other melee weapon, if it has "
                            "one that can be used.";
                h.rule = "24.11";
                h.in_this_game = true;
            } else if constexpr (std::is_same_v<T, ab::IgnoresCover>) {
                h.summary = "The target can't have the benefit of cover against these attacks, so terrain doesn't "
                            "worsen their BS.";
                h.rule = "24.18";
                h.in_this_game = true;
            } else {
                h.summary = "Not in this game yet: weapons with this ability can't be selected (D-071).";
                h.rule = "24";
            }
        },
        ability);
    return h;
}

HelpEntry keyword_help(std::string_view keyword, bool faction) {
    HelpEntry h;
    h.title = upper(keyword);
    h.rule = "02.05";
    if (faction) {
        // M182a (D-201, M183's check): the muster checks read it (25.01), and so do the army rules (22.02).
        h.summary = "Faction keyword: decides which units can be in an army (every unit shares the army's faction, "
                    "25.01) and which army rules a unit gets (22.02). Otherwise it works like any keyword.";
        h.rule = "25.01";
        h.in_this_game = true;
    } else if (h.title == "INFANTRY" || h.title == "BEASTS" || h.title == "SWARM") {
        // M182a (D-201): terrain is in the game since M88 (13.06, 13.08, 13.09).
        h.summary = "Takes cover within a terrain area and can be hidden there (13.08, 13.09), and moves through "
                    "dense terrain features (13.06)." +
                    std::string(h.title == "INFANTRY" ? " Some transports carry only INFANTRY models (18)." : "");
        h.rule = "13";
        h.in_this_game = true;
    } else if (h.title == "MOBILE") {
        // M182a (D-201): 13.06.
        h.summary = "Moves through dense terrain features (13.06), as INFANTRY, BEASTS and SWARM models do.";
        h.rule = "13.06";
        h.in_this_game = true;
    } else if (h.title == "TITANIC") {
        // M182a (D-201): 15.08, 16.01, 24.35 and the mission sequence's set-ups (D-128).
        h.summary = "Can't be the target of Fire Overwatch (15.08). Can start an action while engaged and still shoot "
                    "after starting one (16.01). A Super-Heavy Walker's moves don't pass over TITANIC models (24.35). "
                    "In a mission-pack game a unit with a TITANIC model counts as two set-ups when the players "
                    "alternate deploying (D-128).";
        h.rule = "15.08";
        h.in_this_game = true;
    } else if (h.title == "TOWERING") {
        // M182a (D-201): 22.05 Plunging Fire (M146, D-148), 23.03.
        h.summary = "Plunging Fire: its ranged attacks at a visible unit within 12\" improve its BS by 1 (22.05); "
                    "not by or at AIRCRAFT (23.03).";
        h.rule = "22.05";
        h.in_this_game = true;
    } else if (h.title == "WALKER") {
        // M182a (D-201): 15.11.
        h.summary = "A VEHICLE unit can be the target of Heroic Intervention only if it is a CHARACTER or WALKER "
                    "unit (15.11).";
        h.rule = "15.11";
        h.in_this_game = true;
    } else if (h.title == "BATTLELINE") {
        // M182a (D-201): 25.03.
        h.summary = "Its unit limit in an army is double the battle size's (25.03).";
        h.rule = "25.03";
        h.in_this_game = true;
    } else if (h.title == "EPIC HERO") {
        // M182a (D-201): 25.03, 25.04.
        h.summary = "A unique character: an army can include it only once (25.03), and it can't be given an "
                    "enhancement (25.04).";
        h.rule = "25.03";
        h.in_this_game = true;
    } else if (h.title == "FORTIFICATION") {
        // M182a (D-201): 16.01.
        h.summary = "Can't start an action (16.01). Its own datasheet rules say how it is set up and used.";
        h.rule = "16.01";
        h.in_this_game = true;
    } else if (h.title == "MONSTER" || h.title == "VEHICLE") {
        // D-073 (M63): 17.01 and 17.03 (also 10.06, 06.03 and [HAZARDOUS], 24.15).
        h.summary = "Moves through enemy models that aren't MONSTER or VEHICLE models in a Normal or Advance move "
                    "(not ending on them, 17.01). Can be shot at while engaged, at -1 to hit (17.03). Can fire "
                    "all its ranged weapons while engaged (close-quarters shooting, at -1 to hit, 10.06), and "
                    "suffers 3 mortal wounds instead of 1 from a failed hazard roll (06.03). Just after it ends a "
                    "charge move in your Charge phase, it can use the Crushing Impact Stratagem (15.06, 1 CP): a D6 per "
                    "point of a model's T, each 5+ a mortal wound on an enemy unit engaged with it, each 1 one on it "
                    "(at most 6 each).";
        h.rule = "17.01";
        h.in_this_game = true;
    } else if (h.title == "TRANSPORT" || h.title == "DEDICATED TRANSPORT") {
        // M111 (D-113): 18.
        h.summary = transports_help().summary;
        if (h.title == "DEDICATED TRANSPORT") {
            h.summary += " A unit must start embarked within each DEDICATED TRANSPORT; if every model embarked within "
                         "it has Scouts, the DEDICATED TRANSPORT can make a scout move (24.31).";
        }
        h.rule = "18.01";
        h.in_this_game = true;
    } else if (h.title == "CHARACTER") {
        // M112 (D-114): 15.03 Epic Challenge (and the rules that already read it: 06.02, 24.28, 19).
        h.summary = "Lets the unit use the Epic Challenge core Stratagem (1 CP). " + epic_challenge_help().summary +
                    " Mortal wounds go to a unit's non-CHARACTER models first (06.02), [PRECISION] attacks can pick a "
                    "visible CHARACTER's allocation group (24.28), and a leader's CHARACTER models are their own "
                    "allocation group, resolved last (05.03, 19).";
        h.rule = "15.03";
        h.in_this_game = true;
    } else if (h.title == "SMOKE") {
        // M112 (D-114): 15.10 Smokescreen.
        h.summary = "Lets the unit use the Smokescreen core Stratagem. " + smokescreen_help().summary;
        h.rule = "15.10";
        h.in_this_game = true;
    } else if (h.title == "FLY") {
        // M113 (D-115): 21.03.
        h.summary = taking_to_the_skies_help().summary;
        h.rule = "21.03";
        h.in_this_game = true;
    } else if (h.title == "FRAME") {
        // M115 (D-117): 17.02.
        h.summary = "Measured to and from the closest point of the model itself (not necessarily its base, 17.02); a "
                    "model without a base turns about its central axis. Here every model is measured to its footprint "
                    "on the battlefield, so a FRAME model is measured to its footprint: its base, or for a model with no "
                    "base its hull's footprint.";
        h.rule = "17.02";
        h.in_this_game = true;
    } else if (h.title == "AIRCRAFT") {
        // M114 (D-116): 23.01-23.04.
        h.summary = aircraft_help().summary;
        h.rule = "23.01-23.04";
        h.in_this_game = true;
    } else if (h.title == "EXPLOSIVES" || h.title == "GRENADES") {
        // D-099 (M97): in the game.
        h.summary = "Lets the unit use the Explosives core Stratagem (1 CP) in your Shooting phase, when it is "
                    "unengaged, eligible to shoot and didn't Advance: one of its models throws at an unengaged enemy "
                    "unit within 8\" that it can see, six D6, each 4+ a mortal wound. The unit can still shoot "
                    "afterwards.";
        h.rule = "15.05";
        h.in_this_game = true;
    } else {
        // M182a (D-201): the core rules don't read it; an army rule's record can (with army rules on, D-148).
        h.summary = "A keyword other rules (datasheets, Stratagems, detachments) can refer to. The core rules don't "
                    "use it; with army rules on, the army rules that name it apply to it.";
    }
    return h;
}

HelpEntry shooting_type_help(core::ShootingType type) {
    switch (type) {
        case core::ShootingType::Normal:
            return {"Normal shooting",
                    "The unit is not engaged and did not Advance this turn. Shoots with any of its ranged "
                    "weapons."
                    " After shooting, it is not eligible to start an action (16) until the end of the phase.",
                    "10.04", true};
        case core::ShootingType::Assault:
            return {"Assault shooting",
                    "The unit Advanced this turn and is not engaged. Only its [ASSAULT] weapons can fire."
                    " After shooting, it is not eligible to start an action (16) until the end of the phase.",
                    "10.05", true};
        case core::ShootingType::CloseQuarters:
            return {"Close-quarters shooting",
                    "The unit is engaged and did not Advance. Its models can only fire [CLOSE-QUARTERS] "
                    "(pistol) weapons, at enemy units they are engaged with. MONSTER and VEHICLE models can fire "
                    "any ranged weapon at any target (no [BLAST] at units they are engaged with), at -1 to hit "
                    "unless a [CLOSE-QUARTERS] weapon targets a unit they are engaged with."
                    " After shooting, it is not eligible to start an action (16) until the end of the phase.",
                    "10.06", true};
        case core::ShootingType::Snap:
            return {"Snap shooting",
                    "Only as a rule allows it (Fire Overwatch, 15.08). Every attack is at one visible, eligible enemy "
                    "unit within 24\" of the unit, and only an unmodified hit roll of 6 hits, whatever the BS and the "
                    "modifiers (not a critical hit; [TORRENT] still hits automatically). Hit rolls can't be re-rolled."
                    " After shooting, it is not eligible to start an action (16) until the end of the phase.",
                    "15.09", true};
        case core::ShootingType::Indirect:
            return {"Indirect shooting",
                    "The unit is not engaged, did not Advance and has an [INDIRECT FIRE] weapon. Those weapons can "
                    "target units their model can't see. Each of their attacks is at a target with the benefit of "
                    "cover, its hit roll can't be re-rolled, and an unmodified hit roll of 1-5 fails (1-3 if the unit "
                    "remained stationary this turn and a friendly unit can see the target). The unit's other weapons "
                    "shoot as in Normal shooting."
                    " After shooting, it is not eligible to start an action (16) until the end of the phase.",
                    "10.07", true};
    }
    return {};
}

HelpEntry action_help(const core::ActionDefinition& action) {
    // M108 (D-110): 16.01's card, then the rules that go with every action.
    HelpEntry h;
    h.title = action.name + " (action)";
    std::string units = "any friendly unit";
    if (!action.keywords.empty()) {
        units = "a friendly ";
        for (std::size_t i = 0; i < action.keywords.size(); ++i) units += (i == 0 ? "" : "/") + upper(action.keywords[i]);
        units += " unit";
    }
    if (action.within_objective_range) units += " within range of an objective";
    // M120 (D-122): the card's subject, as the unit starts it.
    switch (action.subject) {
        case core::ActionSubject::None: break;
        case core::ActionSubject::Objective:
            units += std::string(" within range of one ") +
                     (action.objective_kind == core::ObjectiveKind::Central ? "central " : "") + "objective" +
                     (action.exclude_home_objective ? " (not your home objective)" : "") +
                     (action.no_own_markers ? " without your operation markers" : "") +
                     (action.not_tagged.empty() ? "" : " that is not " + action.not_tagged);
            break;
        case core::ActionSubject::TerrainArea:
            units += " within one terrain area";
            if (action.area == core::ActionArea::NotWithinYourTerritory) units += " not within your territory";
            if (action.area == core::ActionArea::WithinOpponentsTerritory) units += " within your opponent's territory";
            if (action.area == core::ActionArea::ObjectiveOrNotWithinYourZone) {
                units += " that is an objective (not your home objective) or not within your deployment zone";
            }
            if (!action.not_tagged.empty()) units += ", not yet " + action.not_tagged;
            break;
        case core::ActionSubject::EnemyUnit:
            units += " (it selects an enemy unit within " + core::format_inches(action.enemy_within_in * core::MM_PER_INCH) +
                     " of and visible to it" + (action.not_tagged.empty() ? "" : ", not " + action.not_tagged + " this turn") +
                     ")";
            break;
    }
    if (action.different_subject) units += "; each unit that starts it this phase needs a different one";
    h.summary = "Starts: " + std::string(core::action_starts_text(action.starts)) +
                (action.from_battle_round > 1 ? ", from battle round " + std::to_string(action.from_battle_round) : "") +
                ". Units: " + units + ". Use limit: " + std::string(core::action_use_limit_text(action.use_limit)) +
                ". Completes: " + std::string(core::action_completes_text(action.completes)) +
                (action.completes_if == core::ActionCondition::UnitControlsSubject ? ", if your unit controls that objective"
                 : action.completes_if == core::ActionCondition::NoEnemyWithinSubject
                     ? ", if no enemy units are within that terrain area"
                     : "") +
                "." +
                (action.restriction == core::ActionRestriction::NotWithOnlyOneMarker
                     ? " It can't be started while there is only one operation marker on the battlefield."
                     : "") +
                (action.effect.empty() ? std::string() : " Effect: " + action.effect) +
                " A unit can't start an action while battle-shocked, engaged (unless TITANIC), with OC 0, after it "
                "Advanced or Fell Back this turn, after it shot this phase or once it started another this turn. Once "
                "it starts one, it can't shoot (unless TITANIC) or declare a charge this turn. It doesn't complete it "
                "if it makes a move (not a pile-in or consolidation move), leaves the battlefield or is battle-shocked.";
    h.rule = "16.01";
    h.in_this_game = true;
    return h;
}

HelpEntry secured_objective_help() {
    HelpEntry h;
    h.title = "Secured objective";
    h.summary = "Some rules let a player's army secure an objective. A secured objective stays under that player's "
                "control, even with none of their units within range of it and on equal levels of control, until "
                "their opponent's level of control over it is greater than theirs at the end of a phase. Then the "
                "opponent controls it and it is no longer secured.";
    h.rule = "14.03";
    h.in_this_game = true;
    return h;
}

HelpEntry strategic_reserves_help() {
    HelpEntry h;
    h.title = "Strategic reserves";
    h.summary = "Units placed in strategic reserves with the army (at most 50% of the points limit; not FORTIFICATIONS) "
                "are not set up during deployment and are not on the battlefield. From the second battle round, in "
                "their player's Move Units step, each one can make an ingress move: it is set up wholly within 6\" of "
                "one or more battlefield edges and more than 8\" from every enemy unit, and before the third battle "
                "round not within the opponent's deployment zone (Deep Strike: anywhere more than 8\" away). Or it "
                "remains stationary and stays in reserves. Units still in reserves at the end of the third battle "
                "round are destroyed. A unit set up this turn gets no [HEAVY] bonus. AIRCRAFT units must start in "
                "reserves and go back there at the end of the opponent's turn (23.01, 23.02); such a repositioned unit "
                "is not destroyed at the end of the third battle round, but any unit still in reserves at the end of "
                "the battle is.";
    h.rule = "20.01-20.04";
    h.in_this_game = true;  // M110 (D-112)
    return h;
}

std::string deployment_order_text(const core::GameState& state) {
    if (core::is_mission_pack(state)) {
        return "The sides take turns setting up one unit at a time, the Defender first; a unit with a TITANIC model "
               "counts as two set-ups (D-128). Once one side is done, the other sets up the rest.";
    }
    return "The sides take turns setting up one unit at a time, the side taking the second turn first (D-081). Once "
           "one side is done, the other sets up the rest.";
}

HelpEntry transports_help() {
    HelpEntry h;
    h.title = "Transports";
    h.summary = "A TRANSPORT carries units embarked within it (its transport capacity says which models and how many); "
                "an embarked unit is not on the battlefield. Units can start the battle embarked. A unit embarks just "
                "after a Normal, Advance or Fall Back move with every model within 3\" of the TRANSPORT (not if it was "
                "set up this turn). In its Movement phase an embarked unit can disembark (unless the TRANSPORT "
                "Advanced or Fell Back this phase): Rapid after the TRANSPORT's Normal or ingress move (set up wholly "
                "within 3\", no charge this turn; after an ingress move by the rules the TRANSPORT followed); "
                "Tactical when it hasn't moved (within 3\", then a Normal or Advance move); Combat when a Tactical "
                "set-up isn't possible (a hazard roll per model, within 6\", may be engaged with the TRANSPORT's "
                "enemies, battle-shocked, no charge). When the TRANSPORT is destroyed, once the attacks are resolved and "
                "before its Deadly Demise, each embarked unit makes an emergency disembark: a hazard roll per model, "
                "set up wholly within 6\" (engaged only if it can't otherwise), models that can't be set up are "
                "destroyed, battle-shocked, no charge. Some rules, a TRANSPORT's own or the unit's, add an Assault disembark after "
                "the TRANSPORT's Normal move (set up wholly within 3\", and the unit can still charge) or a Shock "
                "disembark after its Advance move (wholly within 3\", no charge) (the app's 18.06, 18.07; D-189).";
    h.rule = "18.01-18.05";
    h.in_this_game = true;  // M111 (D-113)
    return h;
}

HelpEntry rapid_ingress_help() {
    HelpEntry h;
    h.title = "Rapid Ingress (1 CP)";
    h.summary = "At the end of your opponent's Movement phase, not in the first battle round: one of your units in "
                "strategic reserves (not AIRCRAFT) makes an ingress move now.";
    h.rule = "15.07";
    h.in_this_game = true;  // M110 (D-112)
    return h;
}

HelpEntry epic_challenge_help() {
    HelpEntry h;
    h.title = "Epic Challenge (1 CP)";
    h.summary = "In the Fight phase, just after one of your CHARACTER units is selected to fight: select one CHARACTER "
                "model in it. Until the end of the phase, that model's melee weapons have [PRECISION] (its attacks can "
                "pick out a visible CHARACTER's allocation group). Offered only when an enemy unit with a CHARACTER "
                "model is within 5\".";
    h.rule = "15.03";
    h.in_this_game = true;  // M112 (D-114)
    return h;
}

HelpEntry smokescreen_help() {
    HelpEntry h;
    h.title = "Smokescreen (1 CP)";
    h.summary = "At the start of your opponent's Shooting phase: one of your SMOKE units. Until the end of the phase, "
                "each attack at that unit, or at a unit the attacking model can't fully see because of that unit's "
                "models, gives its target the benefit of cover (the attack's BS is worse by 1; not against [IGNORES "
                "COVER]).";
    h.rule = "15.10";
    h.in_this_game = true;  // M112 (D-114)
    return h;
}

HelpEntry taking_to_the_skies_help() {
    HelpEntry h;
    h.title = "Taking to the skies";
    h.summary = "A unit with a FLY model can FLY. Each time it is selected to make a normal, advance or fall-back move, "
                "or declares a charge, it can first declare (before any roll) that it takes to the skies: the move's "
                "maximum distance is 2\" less (not with Hover, 24.17), and each FLY model can move through every "
                "model, enemy MONSTERS and VEHICLES too, and every terrain feature; it still can't end its move on a "
                "model or partway through a terrain feature. (Heights aren't modelled here: vertical distance and "
                "ending on top of terrain are left out.)";
    h.rule = "21.03";
    h.in_this_game = true;  // M113 (D-115)
    return h;
}

HelpEntry aircraft_help() {
    HelpEntry h;
    h.title = "Aircraft";
    h.summary = "An AIRCRAFT unit starts in strategic reserves (23.01). Its only move is an ingress move, from the second "
                "battle round (it can also stay in reserves); at the end of its opponent's turn it goes back into "
                "strategic reserves (not at the end of the battle's final turn here), so it can arrive again in its "
                "next Movement phase. Any model can be moved through AIRCRAFT models (not ending on them). A unit that "
                "can't FLY ignores AIRCRAFT units when picking its pile-in, consolidation or surge targets, and a unit "
                "engaged only with AIRCRAFT units can still make a normal or advance move (23.02). An AIRCRAFT unit "
                "can't declare a charge and can only fight FLYING units; only FLYING units can charge it, and only "
                "FLYING models can fight it (23.04). (Plunging Fire, 23.03: it has no effect on attacks made by or at AIRCRAFT units, 22.05.)";
    h.rule = "23.01-23.04";
    h.in_this_game = true;  // M114 (D-116)
    return h;
}

HelpEntry surge_rule_help(const core::SurgeRule& rule) {
    // M113 (D-115): the rule's form, then 21.02's move.
    HelpEntry h;
    h.title = rule.name + " (surge move)";
    std::string units = "every unit";
    if (!rule.keywords.empty()) {
        units = "each ";
        for (std::size_t i = 0; i < rule.keywords.size(); ++i) units += (i == 0 ? "" : "/") + upper(rule.keywords[i]);
        units += " unit";
    }
    if (rule.side) units += std::string(" of Side ") + (*rule.side == core::Side::A ? "A" : "B");
    h.summary = core::surge_rule_text(rule) + ". Has it: " + units + "." +
                (rule.text.empty() ? std::string() : " " + rule.text) + " " + surge_move_help().summary;
    h.rule = "21.01";
    h.in_this_game = true;
    return h;
}

HelpEntry surge_move_help() {
    HelpEntry h;
    h.title = "Surge move";
    h.summary = "A surge move (21.02) is made only when a rule allows it, by a unit that is not battle-shocked, is "
                "unengaged and hasn't moved this phase. Its surge target is the closest enemy unit; each model must end "
                "engaged with it if possible, otherwise as close as possible, and the unit can't end engaged with any "
                "other enemy unit. It can't move again this phase.";
    h.rule = "21.02";
    h.in_this_game = true;  // M113 (D-115)
    return h;
}

HelpEntry secure_rule_help(const core::SecureRule& rule) {
    // M109 (D-111): the rule's form, then 14.03's effect.
    HelpEntry h;
    h.title = rule.name + " (secures objectives)";
    std::string units = "every unit";
    if (!rule.keywords.empty()) {
        units = "each ";
        for (std::size_t i = 0; i < rule.keywords.size(); ++i) units += (i == 0 ? "" : "/") + upper(rule.keywords[i]);
        units += " unit";
    }
    if (rule.side) units += std::string(" of Side ") + (*rule.side == core::Side::A ? "A" : "B");
    h.summary = "At " + core::secure_rule_timing_text(rule) + ", if this unit is controlling an objective (within "
                "range of it, with a model with OC 1 or more, and its player controls it), that objective is secured. "
                "Has it: " + units + "." + (rule.text.empty() ? std::string() : " " + rule.text) + " " +
                secured_objective_help().summary;
    h.rule = "14.03";
    h.in_this_game = true;
    return h;
}

std::vector<EffectLine> hit_modifier_lines(std::span<const core::WeaponSelection> selections, int net) {
    std::vector<EffectLine> out;
    const auto with = [&](core::HitModifierRule rule) {
        return static_cast<std::size_t>(std::count_if(selections.begin(), selections.end(), [&](const core::WeaponSelection& s) {
            return std::find(s.hit_modifier_rules.begin(), s.hit_modifier_rules.end(), rule) != s.hit_modifier_rules.end();
        }));
    };
    const auto of = [&](std::size_t n) {
        return n == selections.size() ? std::string() : " (" + std::to_string(n) + " of " + models(selections.size()) + ")";
    };
    if (const std::size_t n = with(core::HitModifierRule::CloseQuartersMonster); n > 0) {
        out.push_back({"Close-quarters shooting by a MONSTER/VEHICLE: -1 to hit (10.06)" + of(n), EffectKind::Hurts});
    }
    if (const std::size_t n = with(core::HitModifierRule::EngagedMonsterTarget); n > 0) {
        out.push_back({"Engaged MONSTER/VEHICLE target: -1 to hit (17.03)" + of(n), EffectKind::Hurts});
    }
    if (const std::size_t n = with(core::HitModifierRule::Damaged); n > 0) {  // M117 (D-119)
        out.push_back({"Damaged attacker: -1 to hit (24.39)" + of(n), EffectKind::Hurts});
    }
    if (const int capped = core::cap_hit_wound_modifier(net); capped != net) {
        const auto sign = [](int v) { return (v > 0 ? "+" : "") + std::to_string(v); };
        out.push_back({"Net " + sign(net) + " to hit, capped at " + sign(capped) + " (D-011)", net < 0 ? EffectKind::Hurts : EffectKind::Active});
    }
    return out;
}

std::vector<EffectLine> cover_lines(std::span<const core::WeaponSelection> selections, std::optional<int> skill,
                                    const core::Unit* target) {
    if (!skill) return {};  // [TORRENT]: no hit roll, no BS (24.37)
    const std::size_t n = static_cast<std::size_t>(std::count_if(
        selections.begin(), selections.end(), [](const core::WeaponSelection& s) { return s.benefit_of_cover; }));
    if (n == 0) return {};
    const bool stealth = target != nullptr && core::has_stealth(*target);  // M105 (D-107): 24.33
    std::string text = std::string(stealth ? "Benefit of cover (Stealth): BS " : "Benefit of cover: BS ") +
                       std::to_string(*skill) + "+ worsened to " + std::to_string(*skill + 1) +
                       (stealth ? "+ (24.33, 13.08)" : "+ (13.08)");
    if (n != selections.size()) text += " (" + std::to_string(n) + " of " + models(selections.size()) + ")";
    return {EffectLine{text, EffectKind::Hurts}};
}

HelpEntry benefit_of_cover_help() {
    return {"Benefit of cover",
            "A target has the benefit of cover against a model's ranged attacks if every model in it is INFANTRY, "
            "BEASTS or SWARM within a terrain area, or isn't fully visible to the attacker because of terrain in the "
            "way (light or dense features, or obscuring areas). The attacks' BS is worsened by 1 (3+ becomes 4+); an "
            "unmodified 6 still hits (D-089).",
            "13.08", true};
}

HelpEntry monsters_moving_help() {
    return {"Moving MONSTERS and VEHICLES",
            "In a Normal or Advance move, a MONSTER or VEHICLE model can be moved through enemy models that aren't "
            "MONSTER or VEHICLE models (and through friendly models, as any model can). It still can't end on a "
            "model, and the unit must still end unengaged. Fall Back, charge, pile-in and consolidation moves "
            "can't pass enemy models (D-073).",
            "17.01", true};
}

HelpEntry engaged_monster_target_help() {
    return {"Shooting at engaged MONSTERS and VEHICLES",
            "In your Shooting phase an engaged enemy MONSTER or VEHICLE unit can be selected as a target, at -1 to "
            "hit, except for [CLOSE-QUARTERS] weapons fired by a unit engaged with it. [BLAST] weapons can't "
            "target it (Rules Appendix FAQ). The -1 adds to close-quarters shooting's -1, and the net is capped "
            "at -1 (D-011, D-073).",
            "17.03", true};
}

std::vector<EffectLine> effect_lines(const core::WeaponProfile& weapon,
                                     std::span<const core::WeaponSelection> selections,
                                     const core::AttackContext& context, std::optional<core::ShootingType> type,
                                     const core::Unit* target) {
    std::vector<EffectLine> out;
    std::vector<std::vector<core::AbilityEffect>> per;
    for (const core::WeaponSelection& s : selections) per.push_back(core::ability_effects(weapon, s, context, target));
    for (std::size_t i = 0; i < weapon.abilities.size(); ++i) {
        int extra = 0;
        int hit = 0;
        std::size_t active = 0;
        bool unmet = false;  // 24.01 (M100): the ability's keyword condition, against these selections' target
        for (const auto& effects : per) {
            if (i >= effects.size()) continue;
            extra += effects[i].extra_attack_dice;
            hit = std::max(hit, effects[i].hit_modifier);
            active += effects[i].active ? 1 : 0;
            unmet = unmet || effects[i].condition_unmet;
        }
        const std::size_t n = per.size();
        const core::WeaponAbility& a = weapon.abilities[i];
        EffectLine line;
        if (const auto* rf = std::get_if<ab::RapidFire>(&a)) {
            const std::string half = weapon.range_mm ? inches(*weapon.range_mm / 2.0f) : std::string("?");
            const std::string x = rf->random ? core::to_string(*rf->random) : std::to_string(rf->x);  // M102 (D-104)
            line.text = "Rapid Fire " + x + ": ";
            if (active == 0) {
                line.text += "no extra attacks (target beyond half range, " + half + ")";
                line.kind = EffectKind::Inactive;
            } else {
                // M102 (D-104): a random X is rolled per model's weapon with the attack dice.
                line.text += rf->random ? "+" + x + " attack dice per model, rolled with the attack dice ("
                                        : attacks(extra) + " (";
                line.text += active == n ? "target within half range, " + half
                                         : std::to_string(active) + " of " + models(n) + " within half range, " + half;
                line.text += ")";
                line.kind = EffectKind::Active;
            }
        } else if (const auto* blast = std::get_if<ab::Blast>(&a)) {
            const int target_models = selections.empty() ? 0 : selections.front().target_models_at_selection;
            line.text = "Blast " + std::to_string(blast->x) + ": ";
            if (active == 0) {
                line.text += "no extra attacks (fewer than 5 models in the target)";
                line.kind = EffectKind::Inactive;
            } else {
                line.text += attacks(extra) + " (" + std::to_string(target_models) + " models in the target)";
                line.kind = EffectKind::Active;
            }
        } else if (std::holds_alternative<ab::Heavy>(a)) {
            if (hit > 0) {
                line.text = "Heavy: +1 to hit (not engaged, no model moved more than 3\")";
                line.kind = EffectKind::Active;
            } else if (context.type == core::AttackType::Shooting) {
                line.text = "Heavy: no bonus (the unit moved more than 3\" or is engaged)";
                line.kind = EffectKind::Inactive;
            } else {
                line.text = "Heavy: no effect in the Fight phase";
                line.kind = EffectKind::Inactive;
            }
        } else if (std::holds_alternative<ab::Torrent>(a)) {
            line.text = "Torrent: hits automatically";
            line.kind = EffectKind::Active;
        } else if (const auto* sh = std::get_if<ab::SustainedHits>(&a)) {
            const std::string x = sh->random ? core::to_string(*sh->random) : std::to_string(sh->x);  // M102 (D-104)
            line.text = "Sustained Hits " + x + ": each critical hit scores " + x +
                        (sh->x == 1 && !sh->random ? " extra hit" : " extra hits") +
                        (sh->random ? " (rolled for each critical hit)" : "");
            line.kind = EffectKind::Active;
            if (unmet) {  // 24.01 (M100)
                line.text = "Sustained Hits " + x + ": no effect (the target doesn't have the keyword)";
                line.kind = EffectKind::Inactive;
            }
        } else if (std::holds_alternative<ab::LethalHits>(a)) {
            // 24.23 (M100, D-102)
            line.text = unmet ? "Lethal Hits: no effect (the target doesn't have the keyword)"
                        : weapon.has<ab::DevastatingWounds>()
                            ? "Lethal Hits: you choose how many critical hits wound automatically (the rest roll to "
                              "wound for Devastating Wounds)"  // M102 (D-104)
                            : "Lethal Hits: each critical hit wounds automatically";
            line.kind = unmet ? EffectKind::Inactive : EffectKind::Active;
        } else if (std::holds_alternative<ab::Psychic>(a)) {
            line.text = "Psychic: penalties to hit and to BS/WS are ignored";  // 24.29
            line.kind = EffectKind::Active;
        } else if (const auto* cleave = std::get_if<ab::Cleave>(&a)) {
            const int target_models = selections.empty() ? 0 : selections.front().target_models_at_selection;
            line.text = "Cleave " + std::to_string(cleave->x) + ": ";  // 24.06
            if (active == 0) {
                line.text += "no extra attacks (fewer than 5 models in the target, or the attacks are split)";
                line.kind = EffectKind::Inactive;
            } else {
                line.text += attacks(extra) + " (" + std::to_string(target_models) + " models in the target)";
                line.kind = EffectKind::Active;
            }
        } else if (std::holds_alternative<ab::OneShot>(a)) {
            line.text = "One Shot: this is the weapon's one use this battle";  // 24.26
            line.kind = EffectKind::Active;
        } else if (std::holds_alternative<ab::IndirectFire>(a)) {
            // 24.19 / 10.07 (M101, D-103)
            if (type == core::ShootingType::Indirect) {
                const int fails = selections.empty() ? 5 : selections.front().hit_fails_to;
                line.text = "Indirect Fire: the target needn't be visible; it has cover, and hit rolls of 1-" +
                            std::to_string(fails) + " fail";
                line.kind = EffectKind::Active;
            } else {
                line.text = "Indirect Fire: can target units out of sight in Indirect shooting";
                line.kind = EffectKind::Info;
            }
        } else if (std::holds_alternative<ab::PlasmaWarhead>(a)) {
            // M210 (D-240)
            line.text = "Plasma Warhead: attacks each unit within 6\" of its Deathstrike Target marker";
            line.kind = EffectKind::Info;
        } else if (std::holds_alternative<ab::Harpooned>(a)) {
            // M166 (D-172)
            line.text = "Harpooned: a MONSTER or VEHICLE unit hit can be charged with +2 to the charge roll";
            line.kind = EffectKind::Info;
        } else if (std::holds_alternative<ab::Precision>(a)) {
            line.text = "Precision: a visible CHARACTER's group can be selected to take the attacks first";  // 24.28
            line.kind = EffectKind::Active;
        } else if (std::holds_alternative<ab::Hazardous>(a)) {
            line.text = "Hazardous: a hazard roll for the unit after its attacks (1-2: a mortal wound)";
            line.kind = EffectKind::Active;
        } else if (std::holds_alternative<ab::TwinLinked>(a)) {
            line.text = "Twin-linked: the wound rolls can be re-rolled";  // 24.38 (D-072)
            line.kind = EffectKind::Active;
        } else if (std::holds_alternative<ab::ExtraAttacks>(a)) {
            if (context.type == core::AttackType::Fighting) {
                line.text = "Extra Attacks: made in addition to the model's other melee weapon";
                line.kind = EffectKind::Active;
            } else {
                line.text = "Extra Attacks: fought with in addition to another melee weapon";
                line.kind = EffectKind::Info;
            }
        } else if (std::holds_alternative<ab::IgnoresCover>(a)) {
            if (context.type == core::AttackType::Shooting) {
                line.text = "Ignores Cover: the target has no benefit of cover";  // 24.18 (M90)
                line.kind = EffectKind::Active;
            } else {
                line.text = "Ignores Cover: no effect in the Fight phase";
                line.kind = EffectKind::Inactive;
            }
        } else if (std::holds_alternative<ab::DevastatingWounds>(a)) {
            // 24.10 (M99, D-101)
            line.text = "Devastating Wounds: each critical wound inflicts the weapon's Damage as mortal wounds (no save)";
            line.kind = EffectKind::Active;
            if (unmet) {  // 24.01 (M100)
                line.text = "Devastating Wounds: no effect (the target doesn't have the keyword)";
                line.kind = EffectKind::Inactive;
            }
        } else if (const auto* anti = std::get_if<ab::Anti>(&a)) {
            const std::string label = weapon_ability_label(a);
            const std::string name = "Anti" + label.substr(5, label.size() - 6);  // "[ANTI-X Y+]" -> "Anti-X Y+"
            if (active > 0) {
                line.text = name + ": a wound roll of " + std::to_string(anti->threshold) + "+ is a critical wound";
                line.kind = EffectKind::Active;
            } else {
                line.text = name + ": no effect (the target doesn't have the keyword)";
                line.kind = EffectKind::Inactive;
            }
        } else if (const auto* melta = std::get_if<ab::Melta>(&a)) {
            const std::string half = weapon.range_mm ? inches(*weapon.range_mm / 2.0f) : std::string("?");
            line.text = "Melta " + std::to_string(melta->x) + ": ";
            if (active == 0) {
                line.text += "no extra Damage (target beyond half range, " + half + ")";
                line.kind = EffectKind::Inactive;
            } else {
                line.text += "+" + std::to_string(melta->x) + " Damage (";
                line.text += active == n ? "target within half range, " + half
                                         : std::to_string(active) + " of " + models(n) + " within half range, " + half;
                line.text += ")";
                line.kind = EffectKind::Active;
            }
        } else if (std::holds_alternative<ab::Lance>(a)) {
            if (active > 0) {
                line.text = "Lance: +1 to wound (the unit made a charge move this turn)";
                line.kind = EffectKind::Active;
            } else {
                line.text = "Lance: no bonus (the unit made no charge move this turn)";
                line.kind = EffectKind::Inactive;
            }
        } else if (std::holds_alternative<ab::Assault>(a)) {
            if (type == core::ShootingType::Assault) {
                line.text = "Assault: firing after Advancing (Assault shooting)";
                line.kind = EffectKind::Active;
            } else {
                line.text = "Assault: can fire after Advancing";
                line.kind = EffectKind::Info;
            }
        } else if (std::holds_alternative<ab::CloseQuarters>(a)) {
            if (type == core::ShootingType::CloseQuarters) {
                line.text = "Close-quarters: firing while engaged (Close-quarters shooting)";
                line.kind = EffectKind::Active;
            } else {
                line.text = "Close-quarters: can fire while engaged";
                line.kind = EffectKind::Info;
            }
        } else {
            line.text = weapon_ability_label(a) + ": not in this game yet";
            line.kind = EffectKind::NotInGame;
        }
        out.push_back(std::move(line));
    }
    return out;
}

std::optional<HelpEntry> random_attacks_help(const core::WeaponProfile& weapon) {
    if (weapon.attacks.is_fixed()) return std::nullopt;
    HelpEntry h;
    h.title = "Random A (" + core::to_string(weapon.attacks) + ")";
    h.rule = "D-069";
    if (weapon.kind == core::WeaponKind::Melee) {
        // M102 (D-104): rolled before the targets, since they split the weapon's attacks (04.02).
        h.summary = "Random Characteristics: a melee weapon's random A is rolled for each model after it selects the "
                    "weapon and before it selects its targets (they can't be more than its A, and its attacks are "
                    "split between them), with the Roll attacks button (D-104).";
        h.rule = "D-104";
        h.in_this_game = true;
        return h;
    }
    h.summary = "Random Characteristics: rolled for each model and weapon when its attacks are resolved, before the hit "
                "rolls. [BLAST] and [RAPID FIRE] dice are added after the roll.";
    h.in_this_game = true;
    return h;
}

std::optional<HelpEntry> random_damage_help(const core::WeaponProfile& weapon) {
    if (weapon.damage.is_fixed()) return std::nullopt;
    HelpEntry h;
    h.title = "Random D (" + core::to_string(weapon.damage) + ")";
    h.rule = "D-069";
    h.summary = "Random Characteristics: rolled for each attack that inflicts damage, after the model it is allocated to "
                "is selected; excess damage is lost. The defender still orders the casualties once per batch: while "
                "picking, a mark shows the most the roll can do (\"-7?\").";
    h.in_this_game = true;
    return h;
}

std::vector<EffectLine> random_characteristic_lines(const core::WeaponProfile& weapon) {
    std::vector<EffectLine> out;
    if (!weapon.attacks.is_fixed() && weapon.kind == core::WeaponKind::Ranged) {
        out.push_back({"Attacks " + core::to_string(weapon.attacks) +
                           " per model, rolled when the attacks are resolved (D-069)",
                       EffectKind::Info});
    }
    if (!weapon.attacks.is_fixed() && weapon.kind == core::WeaponKind::Melee) {  // M102 (D-104)
        out.push_back({"Attacks " + core::to_string(weapon.attacks) +
                           " per model, rolled before its targets are selected (D-104)",
                       EffectKind::Info});
    }
    if (!weapon.damage.is_fixed()) {
        out.push_back({"Damage " + core::to_string(weapon.damage) +
                           " per attack, rolled once its model is selected (D-069)",
                       EffectKind::Info});
    }
    return out;
}

std::string profile_stats(const core::WeaponProfile& weapon) {
    std::string out = weapon.range_mm                                 ? inches(*weapon.range_mm)
                      : weapon.kind == core::WeaponKind::Ranged ? std::string("N/A")  // M210 (D-240): no target
                                                                 : std::string("Melee");
    out += "  A" + core::to_string(weapon.attacks);
    const char* skill = weapon.kind == core::WeaponKind::Melee ? "WS" : "BS";
    out += std::string("  ") + skill + (weapon.skill ? std::to_string(*weapon.skill) + "+" : std::string(" N/A"));
    out += "  S" + std::to_string(weapon.strength);
    out += "  AP" + std::to_string(weapon.armour_penetration);
    out += "  " + damage_text(weapon.damage);
    return out;
}

std::string damage_text(const core::DiceExpr& damage) {
    const std::string text = core::to_string(damage);
    return text.empty() || text.front() != 'D' ? "D" + text : text;
}

}  // namespace wh40k::client
