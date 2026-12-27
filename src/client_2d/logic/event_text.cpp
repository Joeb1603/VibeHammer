#include "event_text.hpp"

#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "core/geometry/units.hpp"
#include "core/model/dice_expr.hpp"
#include "action_text.hpp"
#include "move_plan.hpp"

namespace wh40k::client {

namespace {

// D-185: "1 wound", "3 wounds": a count and its noun, singular or plural.
template <typename N>
std::string counted(N n, std::string_view noun) {
    return std::to_string(n) + " " + std::string(noun) + (n == 1 ? "" : "s");
}

namespace ev = core::event;

std::string side(core::Side s) { return s == core::Side::A ? "Side A" : "Side B"; }
std::string unit(core::UnitId id) { return "unit " + std::to_string(id.v); }
std::string model(core::ModelId id) { return "model " + std::to_string(id.v); }

// M119 (D-121): a tag's subject or a marker's place. Objectives and terrain areas are numbered from 1 in their lists.
std::string subject(const core::MissionSubject& s) {
    switch (s.kind) {
        case core::SubjectKind::Objective: return "objective " + std::to_string(s.index + 1);
        case core::SubjectKind::TerrainArea: return "terrain area " + std::to_string(s.index + 1);
        case core::SubjectKind::Unit: return unit(core::UnitId{s.index});
    }
    return {};
}
std::string marker_place(const core::MissionSubject& s) {
    return (s.kind == core::SubjectKind::TerrainArea ? "within " : "within range of ") + subject(s);
}
std::string lifetime(const core::MissionTag& t) {
    switch (t.lifetime) {
        case core::TagLifetime::Battle: return "";
        case core::TagLifetime::EndOfTurn: return " until the end of the turn";
        case core::TagLifetime::StartOfOwnersNextTurn: return " until the start of " + side(t.owner) + "'s next turn";
    }
    return "";
}

// Dice faces: "!" marks a critical, "x" a failure.
std::string hit_rolls(const core::HitRolls& r) {
    std::string out;
    for (const auto& roll : r.rolls) {
        if (!out.empty()) out += ' ';
        if (roll.outcome == core::HitOutcome::AutoHit) {
            out += "auto";
            continue;
        }
        out += std::to_string(*roll.unmodified);
        if (roll.modified && *roll.modified != *roll.unmodified) out += "(" + std::to_string(*roll.modified) + ")";
        if (roll.outcome == core::HitOutcome::CriticalHit) out += '!';
        if (roll.outcome == core::HitOutcome::Fail) out += 'x';
    }
    return out;
}

std::string wound_rolls(const core::WoundRolls& r) {
    std::string out;
    for (const auto& roll : r.rolls) {
        if (!out.empty()) out += ' ';
        out += std::to_string(roll.unmodified);
        if (roll.modified != roll.unmodified) out += "(" + std::to_string(roll.modified) + ")";
        if (roll.outcome == core::WoundOutcome::CriticalWound) out += '!';
        if (roll.outcome == core::WoundOutcome::Fail) out += 'x';
    }
    return out;
}

// One die's roll: "3", "5(6)" when modified, with "!" for a critical and "x" for a failure.
std::string wound_roll(const core::WoundRoll& roll) {
    std::string out = std::to_string(roll.unmodified);
    if (roll.modified != roll.unmodified) out += "(" + std::to_string(roll.modified) + ")";
    if (roll.outcome == core::WoundOutcome::CriticalWound) out += '!';
    if (roll.outcome == core::WoundOutcome::Fail) out += 'x';
    return out;
}

std::string ints(const std::vector<int>& v) {
    std::string out;
    for (const int x : v) {
        if (!out.empty()) out += ' ';
        out += std::to_string(x);
    }
    return out;
}

// M104 (D-106): 24.12: the wounds Feel No Pain kept from being lost in these damage results ("" when none rolled).
std::string not_lost_text(const std::vector<const core::DamageResult*>& results) {
    int lost = 0;
    int damage = 0;
    for (const core::DamageResult* d : results) {
        if (d->feel_no_pain.empty()) continue;
        damage += d->damage;
        lost += d->wounds_lost;
    }
    if (damage == 0) return {};
    return "; Feel No Pain rolled for " + counted(damage, "wound") + ", " + std::to_string(lost) + " lost";
}

std::string body(const core::GameEvent& e);

// The second half of the events (MSVC refuses an if-else chain nested more than 128 deep, C1061).
template <typename T>
std::string later_body(const T& x) {
    if constexpr (std::is_same_v<T, ev::DeadlyDemiseNotResolved>) {
        return "The deadly demise of " + model(x.model) + " of " + unit(x.unit) +
               " is not resolved: a side has no models left (D-106, D-007)";  // M182a (D-201): no "the game ends"
    } else if constexpr (std::is_same_v<T, ev::UnreadableAbility>) {
        return unit(x.unit) + "'s \"" + x.text + "\" can't be read, so it is not applied";
    } else if constexpr (std::is_same_v<T, ev::PreBattleStarted>) {
        // M106 (D-108): "Resolve Pre-battle Abilities: Side A resolves first, then the sides alternate".
        return "Resolve Pre-battle Abilities: " + side(x.first) +
               " resolves first, then the sides alternate (scout moves)";
    } else if constexpr (std::is_same_v<T, ev::ScoutMoveSkipped>) {
        return side(x.side) + " makes no scout move with " + unit(x.unit);  // 24.31 (D-108)
    } else if constexpr (std::is_same_v<T, ev::AttachedPartDestroyed>) {
        // M107 (D-109): "The Chaos Lord leading Legionaries 1 is destroyed (19.04)".
        return x.bodyguard ? "Every " + x.name + " model of " + unit(x.unit) + " is destroyed (19.04)"
                           : "The " + x.name + " of " + unit(x.unit) + " is destroyed (19.04)";
    } else if constexpr (std::is_same_v<T, ev::ActionStarted>) {
        // M108 (D-110): "unit 1 starts the action Test Beacon: it can't shoot or charge this turn".
        return unit(x.unit) + " starts the action " + x.name +
               ": until the end of the turn it is not eligible to shoot or declare a charge";
    } else if constexpr (std::is_same_v<T, ev::ActionCompleted>) {
        return unit(x.unit) + " completes the action " + x.name;  // 16.01
    } else if constexpr (std::is_same_v<T, ev::ActionNotCompleted>) {
        // "unit 1 does not complete the action Test Beacon (16.01: unit 1 made a move (Normal))".
        return unit(x.unit) + " does not complete the action " + x.name + " (" + x.reason + ")";
    } else if constexpr (std::is_same_v<T, ev::ObjectiveSecured>) {
        // M109 (D-111): "Side A secures Centre (Test Hold: unit 1 is controlling it)".
        return side(x.side) + " secures " + x.name + " (" + x.rule_name + ": " + unit(x.unit) +
               " is controlling it); it stays under " + side(x.side) +
               "'s control until the opponent's level of control is greater at the end of a phase";
    } else if constexpr (std::is_same_v<T, ev::SecuredObjectiveLost>) {
        // M109 (D-111): "Centre is no longer secured by Side A (Side B's level of control is greater, OC 3 to 1)".
        const std::size_t w = core::side_index(x.side);
        return x.name + " is no longer secured by " + side(x.side) + " (" + side(core::opponent(x.side)) +
               "'s level of control is greater, OC " + std::to_string(x.levels[1 - w]) + " to " +
               std::to_string(x.levels[w]) + ")";
    } else if constexpr (std::is_same_v<T, ev::UnitArrived>) {
        // M110 (D-112): "Side A's unit 3 arrives from strategic reserves (ingress move, Deep Strike)".
        return side(x.side) + "'s " + unit(x.unit) + " arrives from strategic reserves (ingress move" +
               (x.deep_strike ? ", by Deep Strike" : "") + ")";
    } else if constexpr (std::is_same_v<T, ev::ScoutsSetUp>) {
        return side(x.side) + " sets up " + unit(x.unit) +
               " from strategic reserves wholly within its deployment zone (Scouts)";  // 24.31 (D-112)
    } else if constexpr (std::is_same_v<T, ev::ReservesDestroyed>) {
        if (x.final_turn) {
            // M114 (D-116): app 20.01.02.
            return side(x.side) + "'s " + unit(x.unit) +
                   " is in strategic reserves at the end of the battle's final turn, so it is destroyed";
        }
        return side(x.side) + "'s " + unit(x.unit) +
               " has not arrived from strategic reserves by the end of battle round 3, so it is destroyed";
    } else if constexpr (std::is_same_v<T, ev::UnitEmbarked>) {
        // M111 (D-113): "Side A's unit 3 embarks within unit 1 (it is no longer on the battlefield)".
        return side(x.side) + "'s " + unit(x.unit) + " embarks within " + unit(x.transport) +
               " (it is no longer on the battlefield)";
    } else if constexpr (std::is_same_v<T, ev::DisembarkStarted>) {
        if (x.mode == core::DisembarkMode::Emergency) {
            return unit(x.transport) + " is destroyed with " + unit(x.unit) +
                   " embarked within it: it must make an emergency disembark move (hazard rolls, then set up "
                   "wholly within 6\")";
        }
        return unit(x.unit) + " makes a disembark move from " + unit(x.transport) + ": " +
               std::string(core::disembark_mode_name(x.mode)) + " Disembark" +
               (x.mode == core::DisembarkMode::Combat ? " (a hazard roll per model, set up within 6\")"
                : x.mode == core::DisembarkMode::Assault  // M174b (D-189): app 18.06
                    ? " (set up wholly within 3\"; it can still declare a charge)"
                : x.mode == core::DisembarkMode::Shock ? " (set up wholly within 3\"; app 18.07)"
                                                        : " (set up wholly within 3\")");
    } else if constexpr (std::is_same_v<T, ev::UnitDisembarked>) {
        std::string out = side(x.side) + "'s " + unit(x.unit) + " disembarks from " + unit(x.transport) + " (" +
                          std::string(core::disembark_mode_name(x.mode)) +
                          (x.mode == core::DisembarkMode::Emergency ? " disembark move)" : " Disembark)");
        if (!x.destroyed.empty()) {
            out += "; " + std::to_string(x.destroyed.size()) + " model" + (x.destroyed.size() == 1 ? "" : "s") +
                   " could not be set up and " + (x.destroyed.size() == 1 ? "is" : "are") + " destroyed";
        }
        if (x.battle_shocked) out += "; it is battle-shocked";
        if (x.mode == core::DisembarkMode::Tactical) return out + "; it now makes a normal or advance move";
        if (x.mode == core::DisembarkMode::Assault) return out + "; it can still declare a charge this turn";  // D-189
        return out + "; it is not eligible to declare a charge this turn";
    } else if constexpr (std::is_same_v<T, ev::DisembarkCancelled>) {
        return unit(x.unit) + " can't be set up, so it stays embarked within " + unit(x.transport) +
               " (it has not been selected to move)";
    } else if constexpr (std::is_same_v<T, ev::FiringDeckWeapons>) {
        // M111 (D-113): "unit 1 fires 2 weapons from its Firing Deck (Bolt Rifle of model 2, ...)".
        std::string out = unit(x.transport) + " resolves its Firing Deck: ";
        if (x.weapons.empty()) {
            out += "no weapon selected";
        } else {
            out += "it has ";
            for (std::size_t i = 0; i < x.weapons.size(); ++i) {
                if (i > 0) out += ", ";
                out += x.weapons[i] + " (" + model(x.models[i]) + ")";
            }
            out += " for its attacks";
        }
        std::string units;
        for (const core::UnitId u : x.units) units += (units.empty() ? "" : ", ") + unit(u);
        return out + "; " + units + " can't shoot this turn";
    } else if constexpr (std::is_same_v<T, ev::EpicChallengeAccepted>) {
        // M112 (D-114): "Epic Challenge: model 12 of unit 3 has [PRECISION] on its melee weapons this phase".
        return "Epic Challenge: " + model(x.model) + " of " + unit(x.unit) +
               " has [PRECISION] on its melee weapons this phase";
    } else if constexpr (std::is_same_v<T, ev::SmokescreenDeployed>) {
        // M112 (D-114): "Smokescreen: unit 2, and units not fully visible behind it, have cover this phase".
        return "Smokescreen: " + unit(x.unit) + ", and any unit of its army an attacking model can't fully see "
               "because of it, has the benefit of cover this phase";
    } else if constexpr (std::is_same_v<T, ev::TakeToTheSkiesDeclared>) {
        // M113 (D-115): "unit 3 takes to the skies for its Normal move (2" less; through models and terrain)".
        const std::string move = move_type_words(x.move_type) + " move";
        if (!x.take) return unit(x.unit) + " stays on the ground for its " + move;
        return unit(x.unit) + " takes to the skies for its " + move +
               (x.hover ? " (Hover: no distance lost; through models and terrain)"
                        : " (2\" less; through models and terrain)");
    } else if constexpr (std::is_same_v<T, ev::SurgeMoveTriggered>) {
        // M113 (D-115): "Test Surge: unit 2 can make a surge move (unit 1 has shot)".
        return x.rule_name + ": " + unit(x.unit) + " can make a surge move (" + unit(x.attacker) + " has shot)";
    } else if constexpr (std::is_same_v<T, ev::SurgeMoveNotAllowed>) {
        return unit(x.unit) + " can't make its surge move: " + x.reason;
    } else if constexpr (std::is_same_v<T, ev::SurgeMoveDeclined>) {
        return unit(x.unit) + " makes no surge move";
    } else if constexpr (std::is_same_v<T, ev::SurgeMoveStarted>) {
        // M174b (D-189): toward the closest objective instead of a surge target.
        if (x.instead) return unit(x.unit) + " makes a surge move toward the closest objective (no surge target)";
        return unit(x.unit) + " makes a surge move; the surge target is " + unit(x.target);
    } else if constexpr (std::is_same_v<T, ev::SurgeRolled>) {
        // M113 (D-115): "Surge move distance (D6+2): 4+2 = 6"" / "kept from earlier" (D-005).
        if (x.reused) return "Surge move distance: " + std::to_string(x.distance_in) + "\" (kept from earlier, D-005)";
        if (x.faces.empty()) return "Surge move distance: " + std::to_string(x.distance_in) + "\"";
        return "Surge move distance (" + x.expression + "): " + ints(x.faces) + " -> " +
               std::to_string(x.distance_in) + "\"";
    } else if constexpr (std::is_same_v<T, ev::MobileDeclared>) {
        // M115 (D-117): "unit 1 gains MOBILE for its Normal move (Super-Heavy Walker)".
        return unit(x.unit) + (x.gain ? " gains" : " doesn't gain") + " MOBILE for its " +
               move_type_words(x.move_type) + " move (Super-Heavy Walker)";
    } else if constexpr (std::is_same_v<T, ev::MobileRolled>) {
        // M160 (D-166, M2): a record's roll after its move passed a taller terrain feature.
        return (x.rule.empty() ? std::string("Super-Heavy Walker") : x.rule) + " roll for " + unit(x.unit) +
               ": " + std::to_string(x.roll) + (x.battle_shocked ? " -> battle-shocked" : " -> not battle-shocked");
    } else if constexpr (std::is_same_v<T, ev::AircraftPlacedInReserves>) {
        // M114 (D-116): "Side B's unit 4 (AIRCRAFT) returns to strategic reserves at the end of its opponent's
        // turn".
        return side(x.side) + "'s " + unit(x.unit) +
               " (AIRCRAFT) returns to strategic reserves at the end of its opponent's turn";
    } else if constexpr (std::is_same_v<T, ev::TagAdded>) {
        // M119 (D-121): "Side A: objective 2 is consecrated" / "unit 4 is condemned until the start of Side A's
        // next turn".
        return side(x.tag.owner) + ": " + subject(x.tag.subject) + " is " + x.tag.name + lifetime(x.tag);
    } else if constexpr (std::is_same_v<T, ev::TagRemoved>) {
        return side(x.tag.owner) + ": " + subject(x.tag.subject) + " is no longer " + x.tag.name +
               (x.expired ? " (its time is up)" : "");
    } else if constexpr (std::is_same_v<T, ev::OperationMarkerPlaced>) {
        // M119 (D-121): "Side B places an operation marker within range of objective 3".
        return side(x.marker.owner) + " places an operation marker " + marker_place(x.marker.place);
    } else if constexpr (std::is_same_v<T, ev::OperationMarkerRemoved>) {
        return side(x.marker.owner) + "'s operation marker " + marker_place(x.marker.place) +
               " is removed from the battlefield";
    } else if constexpr (std::is_same_v<T, ev::MissionVpScored>) {
        // M121 (D-123): "Side A scores 3 VP for Battlefield Dominance (block 2, row 1: 1 counted; 15 VP from
        // cards)", with the VP over a cap.
        std::string s = side(x.side) + " scores " + std::to_string(x.vp) + " VP for " + x.card_name + " (block " +
                        std::to_string(x.block + 1) + ", row " + std::to_string(x.row + 1) + ": " +
                        std::to_string(x.count) + " counted; " + std::to_string(x.total) + " VP from cards)";
        if (x.ignored > 0) s += "; " + std::to_string(x.ignored) + " VP over a cap are ignored";
        return s;
    } else if constexpr (std::is_same_v<T, ev::CardItemsSelected>) {
        // M122 (D-124): "Side A selects 2 for Punishment (rule 1, for unit 4): 7, 9".
        std::string s = side(x.side) + " selects " + std::to_string(x.items.size()) + " for " + x.card_name +
                        " (rule " + std::to_string(x.rule + 1) +
                        (x.unit ? ", for unit " + std::to_string(x.unit->v) : std::string()) + ")";
        for (std::size_t i = 0; i < x.items.size(); ++i) s += (i == 0 ? ": " : ", ") + std::to_string(x.items[i]);
        return s;
    } else if constexpr (std::is_same_v<T, ev::RollOffRolled>) {
        // M126 (D-128): "Side A rolls 4 in the roll-off for the first turn".
        return side(x.side) + " rolls " + std::to_string(x.roll) + " in the roll-off for " +
               (x.purpose == core::RollOffPurpose::FirstTurn ? "the first turn" : "Attacker and Defender");
    } else if constexpr (std::is_same_v<T, ev::RollOffResolved>) {
        // M126 (D-128): "Side B wins the roll-off for the first turn (2 to 5)", or "... is a tie (3 to 3): both
        // roll again".
        const std::string what =
            x.purpose == core::RollOffPurpose::FirstTurn ? "the first turn" : "Attacker and Defender";
        const std::string score = "(" + std::to_string(x.rolls[0]) + " to " + std::to_string(x.rolls[1]) + ")";
        if (!x.winner) return "The roll-off for " + what + " is a tie " + score + ": both roll again";
        return side(*x.winner) + " wins the roll-off for " + what + " " + score +
               (x.purpose == core::RollOffPurpose::FirstTurn ? " and takes the first turn" : std::string());
    } else if constexpr (std::is_same_v<T, ev::SecondaryMissionsChosen>) {
        return side(x.side) + " has chosen their secondary missions";  // M127 (D-129): secretly
    } else if constexpr (std::is_same_v<T, ev::SecondaryMissionsRevealed>) {
        std::string s = "Secondary missions revealed:";
        for (const core::Side sd : {core::Side::A, core::Side::B}) {
            const std::size_t i = core::side_index(sd);
            s += " " + side(sd) + " " +
                 (x.modes[i] == core::SecondaryMode::Fixed ? std::string("Fixed") : std::string("Tactical"));
            for (std::size_t k = 0; k < x.fixed[i].size(); ++k) s += (k == 0 ? " (" : ", ") + x.fixed[i][k];
            if (!x.fixed[i].empty()) s += ")";
            s += sd == core::Side::A ? ";" : "";
        }
        return s;
    } else if constexpr (std::is_same_v<T, ev::SecondaryMissionDrawn>) {
        return side(x.side) + " draws the secondary mission " + x.card;
    } else if constexpr (std::is_same_v<T, ev::SecondaryMissionDiscarded>) {
        switch (x.why) {
            case core::SecondaryDiscard::WhenDrawn: return side(x.side) + " discards " + x.card + " (WHEN DRAWN)";
            case core::SecondaryDiscard::ShuffledBack:
                return side(x.side) + " will shuffle " + x.card + " back into their deck (WHEN DRAWN)";
            case core::SecondaryDiscard::Swap:
                return side(x.side) + " spends 1 CP to discard " + x.card + " (" + std::to_string(x.cp) + " CP left)";
            case core::SecondaryDiscard::EndOfTurn:
                return side(x.side) + " discards " + x.card + " (" + std::to_string(x.cp) + " CP)";
        }
        return side(x.side) + " discards " + x.card;
    } else if constexpr (std::is_same_v<T, ev::SecondaryMissionAchieved>) {
        return side(x.side) + " achieves " + x.card + ": " + std::to_string(x.vp) + " VP";
    } else if constexpr (std::is_same_v<T, ev::AttackerChosen>) {
        // M126 (D-128): "Side A decides: Side B is the Attacker, Side A the Defender".
        return side(x.chooser) + " decides: " + side(x.attacker) + " is the Attacker, " +
               side(core::opponent(x.attacker)) + " the Defender";
    } else if constexpr (std::is_same_v<T, ev::RollChangedByRule>) {
        // M147 (D-149): "Veterans of the Long War re-rolls (Wound): 1 -> 5, 1 -> 3; Wound rolls ...", or
        // "Stand-in sets (Hit): 3 -> 6; Hit rolls ...".
        std::string rules;
        for (std::size_t i = 0; i < x.rules.size(); ++i) rules += (i == 0 ? "" : ", ") + x.rules[i];
        std::string changed;
        for (const std::size_t d : x.dice) {
            if (d >= x.before.size() || d >= x.after.size()) continue;
            changed += (changed.empty() ? "" : ", ") + std::to_string(x.before[d]) + " -> " +
                       std::to_string(x.after[d]);
        }
        return (rules.empty() ? std::string("A rule") : rules) + (x.set_to ? " sets (" : " re-rolls (") +
               std::string(core::roll_kind_name(x.roll)) + "): " + changed + "; " +
               std::visit([](const auto& r) { return body(core::GameEvent{r}); }, x.result);
    } else if constexpr (std::is_same_v<T, ev::RuleUsed>) {
        // M148 (D-150): "Side A uses Dark Pacts (unit 3)".
        return side(x.side) + " uses " + x.rule + (x.unit ? " (" + unit(*x.unit) + ")" : std::string());
    } else if constexpr (std::is_same_v<T, ev::RuleOptionChosen>) {
        return x.rule + (x.unit ? " (" + unit(*x.unit) + ")" : std::string()) + ": " +
               (x.label.empty() ? "option " + std::to_string(x.option + 1) : x.label);
    } else if constexpr (std::is_same_v<T, ev::RuleUnitsSelected>) {
        std::string us;
        for (const core::UnitId u : x.units) us += (us.empty() ? "" : ", ") + unit(u);
        return side(x.side) + " selects " + us + " (" + x.rule +
               (x.as.empty() ? std::string() : ": " + x.as) + ")";
    } else if constexpr (std::is_same_v<T, ev::RuleTestTaken>) {
        // M148 (D-150): "Dark Pacts: unit 3's Leadership test: 4+2 = 6 vs 6+, passed".
        std::string dice = std::to_string(x.roll.roll.dice[0]) + "+" + std::to_string(x.roll.roll.dice[1]);
        if (x.roll.third_die) dice += "+" + std::to_string(*x.roll.third_die);
        if (x.roll.modifier != 0) dice += (x.roll.modifier > 0 ? "+" : "") + std::to_string(x.roll.modifier);
        return x.rule + ": " + unit(x.unit) + "'s " + (x.battle_shock ? "Battle-shock" : "Leadership") +
               " test: " + dice + " = " + std::to_string(x.roll.total()) + " vs " +
               std::to_string(x.roll.target) + "+, " + (x.roll.success ? "passed" : "failed") +
               (x.becomes_battle_shocked ? " (battle-shocked)" : "");
    } else if constexpr (std::is_same_v<T, ev::RuleDiceRolled>) {
        std::string dice;
        for (const int d : x.dice) dice += (dice.empty() ? "" : ", ") + std::to_string(d);
        // M149 (D-151): "FLESHY CURSE: rolled 3 (row 2 of its table)", "ENDLESS SWARM: rolled 2 -> up to 4
        // models return to unit 5", "INFERNAL VIGOUR: rolled 6 -> 4 wounds healed on unit 2".
        if (x.row) return x.rule + ": rolled " + dice + " (row " + std::to_string(*x.row + 1) + " of its table)";
        // M150 (D-152): "SKULKING HORRORS: rolled 4 -> a Normal move of up to 4\"".
        if (x.move_in > 0) {
            return x.rule + ": rolled " + dice + " -> a Normal move of up to " + std::to_string(x.move_in) + "\"" +
                   (x.unit ? " for " + unit(*x.unit) : std::string());
        }
        if (x.heal > 0) {
            return x.rule + ": rolled " + dice + " -> " +
                   (x.return_models ? "up to " + counted(x.heal, "model") + " return"
                                    : counted(x.heal, "wound") + " healed") +
                   (x.unit ? std::string(x.return_models ? " to " : " on ") + unit(*x.unit) : std::string());
        }
        if (x.on > 0) {
            return x.rule + ": rolled " + dice + " (" + std::to_string(x.on) + "+ " +
                   (x.success ? "succeeds)" : "fails)");
        }
        return x.rule + ": " + dice + " -> " + counted(x.mortal_wounds, "mortal wound") +
               (x.unit ? " on " + unit(*x.unit) : std::string());
    } else if constexpr (std::is_same_v<T, ev::ModelHealed>) {
        // M149 (D-151): "INFERNAL VIGOUR: model 4 of unit 2 heals 1 wound (3 W left)" (app 02.02.04).
        return x.rule + ": " + model(x.model) + " of " + unit(x.unit) + " heals 1 wound (" +
               std::to_string(x.wounds_remaining) + " W left)";
    } else if constexpr (std::is_same_v<T, ev::UnitRedeployed>) {
        // M150 (D-152): app 03.02.03.
        if (x.returned) return unit(x.unit) + " had no legal place and returns where it was (D-152)";
        return unit(x.unit) + (x.reserves ? " is redeployed into strategic reserves"
                                          : " is removed from the battlefield to be redeployed");
    } else if constexpr (std::is_same_v<T, ev::FightOnDeathRolled>) {
        // M151 (D-153): "DEATH FRENZY: model 4 of unit 2 is destroyed: D6 -> 5 (4+): it fights before it is
        // removed" (app 05.04.05).
        return x.rule + ": " + model(x.model) + " of " + unit(x.unit) + " is destroyed: D6 -> " +
               std::to_string(x.roll) + " (" + std::to_string(x.on) + "+): " +
               (!x.stays   ? "it is removed"
                : x.shoots ? "it shoots before it is removed"  // M204 (D-234)
                           : "it fights with its unit before it is removed");
    } else if constexpr (std::is_same_v<T, ev::FightingDeadRemoved>) {
        // M151 (D-153): app 05.04.05.
        return model(x.model) + " of " + unit(x.unit) + (x.shot ? " is removed from play (D-234)" : " has fought and is removed from play (05.04.05)");
    } else if constexpr (std::is_same_v<T, ev::UnitPlacedInReserves>) {
        // M160 (D-166, R1): "WARP PORTALS: Side A's unit 4 is removed from the battlefield and placed into
        // strategic reserves".
        return x.rule + ": " + side(x.side) + "'s " + unit(x.unit) +
               " is removed from the battlefield and placed into strategic reserves";
    } else if constexpr (std::is_same_v<T, ev::ModelReturned>) {
        // M149 (D-151): "ENDLESS SWARM: model 9 returns to unit 5 (1 W)" / "... is revived in unit 5 (1 W)".
        return x.rule + ": " + model(x.model) + (x.revived ? " is revived in " : " returns to ") + unit(x.unit) +
               " (" + std::to_string(x.wounds_remaining) + " W)";
    } else if constexpr (std::is_same_v<T, ev::UnitAddedToArmy>) {
        // M168b (D-175): "SEED SPORE MINES: Side A adds unit 9 to its army (in strategic reserves)".
        return x.rule + ": " + side(x.side) + " adds " + unit(x.unit) + " to its army" +
               (x.reserves ? " (in strategic reserves)" : "");
    } else if constexpr (std::is_same_v<T, ev::UnitSetUpByRule>) {
        return x.rule + ": " + side(x.side) + "'s " + unit(x.unit) + " is set up on the battlefield";
    } else if constexpr (std::is_same_v<T, ev::MarkerChanged>) {
        // "SURPRISE ASSAULT: Side B places a Tunnel Marker at (21.3", 28.0")" / "... Side B's Tunnel Marker is removed
        // (unit 4 ended a move near it)".
        if (!x.removed) {
            const auto one = [](float mm) {
                const long tenths = std::lround(core::mm_to_inches(mm) * 10.0f);
                return std::to_string(tenths / 10) + "." + std::to_string(std::labs(tenths % 10));
            };
            return x.rule + ": " + side(x.side) + " places a " + x.name + " at (" + one(x.position.x) + "\", " +
                   one(x.position.y) + "\")";
        }
        return x.rule + ": " + side(x.side) + "'s " + x.name + " is removed" +
               (x.by ? " (" + unit(*x.by) + " ended a move near it)" : std::string());
    } else if constexpr (std::is_same_v<T, ev::ModelAdded>) {
        return x.rule + ": a " + x.type + " (" + model(x.model) + ") is added to " + unit(x.unit);
    } else if constexpr (std::is_same_v<T, ev::ModelSetBackUp>) {
        return x.rule + ": " + model(x.model) + " of " + unit(x.unit) + " rolled " + std::to_string(x.roll) +
               " (" + std::to_string(x.on) + "+ needed): " +
               (x.set_up ? "set back up with its full wounds" : "not set back up");
    } else if constexpr (std::is_same_v<T, ev::DatasheetChanged>) {
        return x.rule + ": " + unit(x.unit) + " now uses the " + x.to + " datasheet instead of " + x.from;
    } else if constexpr (std::is_same_v<T, ev::ArrivalDenied>) {
        return x.rule + ": " + side(x.side) + "'s " + unit(x.unit) +
               " goes back into strategic reserves and cannot arrive this turn";
    } else if constexpr (std::is_same_v<T, ev::AttacksDropped>) {
        return x.rule + ": " + unit(x.attacker) + " cannot target " + unit(x.target) +
               " this phase; its attacks at it are not made";
    } else if constexpr (std::is_same_v<T, ev::AbilitiesCopied>) {
        if (x.restored) return x.rule + ": " + model(x.model) + " of " + unit(x.unit) + " has its own abilities again";
        return x.rule + ": " + model(x.model) + " of " + unit(x.unit) + " has the datasheet abilities of " +
               (x.from ? model(*x.from) : std::string("the selected model")) + " instead of its own";
    } else if constexpr (std::is_same_v<T, ev::LeaderAttached>) {
        return x.rule + ": " + unit(x.leader) + " is set up and attaches to " + unit(x.bodyguard) +
               " as its Leader (19.01)";
    } else if constexpr (std::is_same_v<T, ev::DoctrineActive>) {
        // M173 (D-180): "Combat Doctrines: the assault doctrine is active for unit 3".
        return x.rule + ": the " + x.doctrine + " doctrine is active for " + unit(x.unit) +
               (x.in_addition ? " (in addition to any other)" : "");
    } else if constexpr (std::is_same_v<T, ev::ObjectiveStateChanged>) {
        // M174 (D-187): "MORTIS SNARES: objective 'North' is snared (Side A)" / "... is no longer snared".
        return x.rule + ": objective '" + x.name + "' is " + (x.ended ? "no longer " : "") + x.state + " (" +
               side(x.side) + ")";
    } else if constexpr (std::is_same_v<T, ev::ChargeTargetsCleared>) {
        // M181b (D-199): "Combat Embarkation: unit 7 selects new charge targets for its charge move (11.04)".
        return x.rule + ": " + unit(x.unit) + " selects new charge targets for its charge move (11.04)";
    } else if constexpr (std::is_same_v<T, ev::OrderIssued>) {
        // M202 (D-232): "Voice of Command: unit 3 issues the Take Aim! Order to unit 5 and unit 6".
        std::string to;
        for (std::size_t i = 0; i < x.units.size(); ++i) {
            to += (i == 0 ? "" : i + 1 == x.units.size() ? " and " : ", ") + unit(x.units[i]);
        }
        if (!x.model) return x.rule + ": " + to + " is affected by the " + x.order + " Order" +
                             (x.in_addition ? " (in addition to its other Orders)" : "");
        return x.rule + ": " + unit(x.unit) + " issues the " + x.order + " Order to " + to +
               (x.in_addition ? " (in addition to their other Orders)" : "");
    } else if constexpr (std::is_same_v<T, ev::OrderEnded>) {
        // M202 (D-232): "the Take Aim! Order ceases to affect unit 5 (it is battle-shocked)".
        return "the " + x.order + " Order ceases to affect " + unit(x.unit) +
               (x.replaced ? " (a new Order replaces it)" : " (it is battle-shocked, Voice of Command)");
    } else {
        static_assert(sizeof(T) == 0, "unhandled event");
    }
}

std::string body(const core::GameEvent& e) {
    return std::visit(
        [](const auto& x) -> std::string {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, ev::BattleRoundStarted>) {
                return "Battle round " + std::to_string(x.round) + " starts";
            } else if constexpr (std::is_same_v<T, ev::BattleRoundEnded>) {
                return "Battle round " + std::to_string(x.round) + " ends";
            } else if constexpr (std::is_same_v<T, ev::TurnStarted>) {
                return side(x.side) + "'s turn starts";
            } else if constexpr (std::is_same_v<T, ev::TurnEnded>) {
                return side(x.side) + "'s turn ends";
            } else if constexpr (std::is_same_v<T, ev::PhaseStarted>) {
                return std::string(core::phase_name(x.phase)) + " phase starts";
            } else if constexpr (std::is_same_v<T, ev::PhaseEnded>) {
                return std::string(core::phase_name(x.phase)) + " phase ends";
            } else if constexpr (std::is_same_v<T, ev::UnitRemainedStationary>) {
                // M110 (D-112): app 09.02.01: a unit in strategic reserves that is not set up stays there.
                if (x.in_reserves) return unit(x.unit) + " remains stationary: it stays in strategic reserves";
                if (x.embarked) return unit(x.unit) + " remains stationary: it stays embarked within its TRANSPORT";  // D-113
                return unit(x.unit) + " remains stationary";
            } else if constexpr (std::is_same_v<T, ev::MoveStarted>) {
                std::string text = unit(x.unit) + " starts a " + move_type_words(x.move_type) +
                                   " move";
                if (x.mode) text += " (" + std::string(core::fall_back_mode_name(*x.mode)) + ")";
                return text;
            } else if constexpr (std::is_same_v<T, ev::AdvanceRolled>) {
                return "Advance roll: " + std::to_string(x.roll) + (x.reused ? " (kept from earlier, D-005)" : "");
            } else if constexpr (std::is_same_v<T, ev::HazardRollsMade>) {
                return "Hazard rolls: " + ints(x.rolls.rolls) + " -> " + counted(x.rolls.mortal_wounds, "mortal wound");
            } else if constexpr (std::is_same_v<T, ev::MortalWoundsInflicted>) {
                std::vector<const core::DamageResult*> results;
                for (const auto& d : x.result.steps) results.push_back(&d);
                return counted(x.result.steps.size(), "mortal wound") + " on " + unit(x.unit) + ", " +
                       std::to_string(x.result.models_destroyed) + " destroyed" + not_lost_text(results);
            } else if constexpr (std::is_same_v<T, ev::ModelMoveProposed>) {
                // D-074 part 3: "turns 45° then moves 3.00\"" when the path turns the model (no facings: as before).
                if (x.facings.empty()) return model(x.model) + " moves " + core::format_inches(x.distance_mm);
                return model(x.model) + " " + describe_path(x.path, x.facings, true);
            } else if constexpr (std::is_same_v<T, ev::UnitMoveCommitted>) {
                return unit(x.unit) + " ends its " + move_type_words(x.move_type) + " move";
            } else if constexpr (std::is_same_v<T, ev::UnitMoveReverted>) {
                return unit(x.unit) + "'s move is undone" +
                       (x.reasons.empty() ? std::string(" (reset)") : ": " + x.reasons.front());
            } else if constexpr (std::is_same_v<T, ev::BattleShockRolled>) {
                return "Battle-shock roll for " + unit(x.unit) + ": " +
                       std::to_string(x.roll.leadership.total()) + " vs " +
                       std::to_string(x.roll.leadership.target) + "+ -> " +
                       (x.roll.becomes_battle_shocked ? "battle-shocked" : "passed");
            } else if constexpr (std::is_same_v<T, ev::ShootingStarted>) {
                return unit(x.unit) + " shoots (" + std::string(core::shooting_type_name(x.type)) + " shooting, " +
                       counted(x.selections.size(), "weapon") + ")";
            } else if constexpr (std::is_same_v<T, ev::ChargeDeclared>) {
                return unit(x.unit) + " declares a charge";
            } else if constexpr (std::is_same_v<T, ev::ChargeRolled>) {
                std::string targets;
                for (const auto t : x.eligible_targets) targets += (targets.empty() ? "" : ", ") + unit(t);
                // M96 (D-097): 15.11 Into the Fray: "= 9, Into the Fray 6\"".
                std::string capped = x.capped ? ", Into the Fray " + std::to_string(*x.capped) + "\"" : "";
                // M113 (D-115): 21.03: "= 9", taking to the skies 7"".
                if (x.skies_distance) capped += ", taking to the skies " + std::to_string(*x.skies_distance) + "\"";
                return "Charge roll: " + ints({x.roll.dice[0], x.roll.dice[1]}) + " = " +
                       std::to_string(x.roll.total()) + "\"" + capped + " -> " +
                       (targets.empty() ? std::string("no unit can be a charge target") : "can charge " + targets);
            } else if constexpr (std::is_same_v<T, ev::ChargeTargetsSelected>) {
                std::string targets;
                for (const auto t : x.targets) targets += (targets.empty() ? "" : ", ") + unit(t);
                return unit(x.unit) + " charges " + targets;
            } else if constexpr (std::is_same_v<T, ev::ChargeResolved>) {
                return x.charge_move_made ? unit(x.unit) + " completes its charge (Fights First until end of turn)"
                                          : "Charge fails: " + x.reason;
            } else if constexpr (std::is_same_v<T, ev::PileInStarted>) {
                std::string targets;
                for (const auto t : x.targets) targets += (targets.empty() ? "" : ", ") + unit(t);
                return unit(x.unit) + " piles in towards " + targets;
            } else if constexpr (std::is_same_v<T, ev::UnitSelectedToFight>) {
                return unit(x.unit) + " is selected to fight (" + std::string(core::fight_type_name(x.type)) +
                       " fight" + (x.forced ? ", forced by an Engaging Consolidation)" : ")");
            } else if constexpr (std::is_same_v<T, ev::FightPassed>) {
                return side(x.side) + " passes";
            } else if constexpr (std::is_same_v<T, ev::MeleeAttacksDeclared>) {
                return x.selections.empty() ? unit(x.unit) + " has no model that can make melee attacks"
                                            : unit(x.unit) + " fights with " +
                                                  counted(x.selections.size(), "weapon");
            } else if constexpr (std::is_same_v<T, ev::FightStepEnded>) {
                return "Fight step ends: " + x.reason;
            } else if constexpr (std::is_same_v<T, ev::ConsolidationStarted>) {
                // M90 (D-091): "unit 1 consolidates (Objective, Centre)".
                return unit(x.unit) + " consolidates (" + std::string(core::consolidation_mode_name(x.mode)) +
                       (x.objective_name.empty() ? "" : ", " + x.objective_name) + ")";
            } else if constexpr (std::is_same_v<T, ev::UnitsForcedToFight>) {
                std::string units;
                for (const auto u : x.units) units += (units.empty() ? "" : ", ") + unit(u);
                return units + " must now fight (Engaging Consolidation)";
            } else if constexpr (std::is_same_v<T, ev::CommandPointGained>) {
                return side(x.side) + " gains 1 CP (" + std::to_string(x.total) + " CP)";
            } else if constexpr (std::is_same_v<T, ev::BattleShockEnded>) {
                return unit(x.unit) + " is no longer battle-shocked";
            } else if constexpr (std::is_same_v<T, ev::ModelRemovedForCoherency>) {
                return model(x.model) + " of " + unit(x.unit) + " is removed to restore coherency (destroyed)";
            } else if constexpr (std::is_same_v<T, ev::AttackBatchesGathered>) {
                int dice = 0;
                std::vector<core::RandomAttackDice> random;  // D-069: rolled when each batch is resolved
                for (const auto& b : x.batches) {
                    dice += b.attack_dice;
                    random.insert(random.end(), b.random_attacks.begin(), b.random_attacks.end());
                }
                // D-185: "batch" is the engine's word; a player reads the groups of attacks by weapon and target.
                return unit(x.attacker) + " attacks: " + attack_count_text(dice, random) + " attack dice in " +
                       counted(x.batches.size(), "group");
            } else if constexpr (std::is_same_v<T, ev::AttackBatchSelected>) {
                return "Group " + std::to_string(x.batch + 1) + ": " + std::to_string(x.attack_dice) + " dice at " +
                       unit(x.target);
            } else if constexpr (std::is_same_v<T, ev::HitRollsMade>) {
                std::string text = "Hit rolls: " + hit_rolls(x.rolls) + " -> " + std::to_string(x.rolls.hits()) + " hits";
                if (x.rolls.sustained_hits > 0) {
                    text += " (" + std::to_string(x.rolls.sustained_hits) + " from [SUSTAINED HITS])";  // 24.36
                }
                return text;
            } else if constexpr (std::is_same_v<T, ev::WoundRollsMade>) {
                // 24.23 (M100): "..., 2 automatic (Lethal Hits)" when critical hits wounded without a roll.
                return "Wound rolls (" + std::to_string(x.rolls.required) + "+): " + wound_rolls(x.rolls) + " -> " +
                       std::to_string(x.rolls.wounds()) + " wounds" +
                       (x.rolls.automatic > 0 ? ", " + std::to_string(x.rolls.automatic) + " automatic (Lethal Hits)"
                                              : std::string());
            } else if constexpr (std::is_same_v<T, ev::AllocationOrderDeclared>) {
                return "Allocation order declared for " + unit(x.target) + " (" + counted(x.groups.size(), "group") + ")";
            } else if constexpr (std::is_same_v<T, ev::SaveRollsMade>) {
                return "Save rolls for " + unit(x.target) + ": " + ints(x.rolls);
            } else if constexpr (std::is_same_v<T, ev::SavesResolved>) {
                int failed = 0;
                std::string rolls;  // D-069: each random D, rolled once its model was selected
                for (const auto& s : x.result.steps) {
                    failed += s.damage ? 1 : 0;
                    if (!s.damage || !s.damage_roll) continue;
                    rolls += (rolls.empty() ? "" : ", ") + std::to_string(s.damage->damage) + " (rolled " +
                             ints(s.damage_roll->dice) + ") on " + model(s.damage->model) +
                             (s.damage->destroyed ? " (destroyed)" : "");
                }
                std::vector<const core::DamageResult*> results;
                for (const auto& s : x.result.steps) {
                    if (s.damage) results.push_back(&*s.damage);
                }
                return counted(failed, "failed save") + ", " + std::to_string(x.result.models_destroyed) +
                       " destroyed" + not_lost_text(results) +
                       (x.result.attacks_lost > 0 ? ", " + std::to_string(x.result.attacks_lost) + " attacks lost"
                                                  : std::string()) +
                       (rolls.empty() ? std::string() : "; damage rolls: " + rolls);
            } else if constexpr (std::is_same_v<T, ev::ModelDestroyed>) {
                return model(x.model) + " of " + unit(x.unit) + " is destroyed";
            } else if constexpr (std::is_same_v<T, ev::UnitDestroyed>) {
                return unit(x.unit) + " is destroyed";
            } else if constexpr (std::is_same_v<T, ev::AttacksLost>) {
                // D-069: a random A not rolled yet is lost unrolled.
                return attack_count_text(x.attack_dice, x.random_attacks) + " attacks against " + unit(x.target) +
                       " are lost" + (x.random_attacks.empty() ? "" : " (not rolled)");
            } else if constexpr (std::is_same_v<T, ev::GameOver>) {
                if (x.vp && x.points) {
                    // D-084: "Battle round 5 ends: Side A wins on victory points (23 to 19)", the winner's first; on
                    // equal VP the points destroyed decide.
                    const core::VpTally& v = *x.vp;
                    const core::PointsTally& p = *x.points;
                    const std::string round = "Battle round " + std::to_string(p.battle_round) + " ends: ";
                    if (v.total[0] != v.total[1]) {
                        const std::size_t w = core::side_index(*x.winner);
                        return round + side(*x.winner) + " wins on victory points (" + std::to_string(v.total[w]) +
                               " to " + std::to_string(v.total[1 - w]) + ")";
                    }
                    const std::string equal = "equal victory points (" + std::to_string(v.total[0]) + " each)";
                    if (!x.winner) return round + "a draw: " + equal + " and equal points destroyed (" + p.display[0] + " each)";
                    const std::size_t w = core::side_index(*x.winner);
                    return round + side(*x.winner) + " wins on points destroyed (" + p.display[w] + " to " +
                           p.display[1 - w] + ") after " + equal;
                }
                if (x.points) {
                    // D-076: "Battle round 5 ends: Side A wins on points destroyed (412.5 to 380)", the winner's first.
                    const core::PointsTally& p = *x.points;
                    const std::string round = "Battle round " + std::to_string(p.battle_round) + " ends: ";
                    if (!x.winner) return round + "a draw on points destroyed (" + p.display[0] + " each)";
                    const std::size_t w = core::side_index(*x.winner);
                    return round + side(*x.winner) + " wins on points destroyed (" + p.display[w] + " to " +
                           p.display[1 - w] + ")";
                }
                return "Game over: " + x.reason;
            } else if constexpr (std::is_same_v<T, ev::WoundRollsRerolled>) {
                // 24.38 (D-072): each re-rolled die, old -> new, then the batch's new total.
                const std::string total = std::to_string(x.rolls.wounds()) + " wound" + (x.rolls.wounds() == 1 ? "" : "s");
                if (x.rerolls.empty()) return "Wound rolls kept, none re-rolled ([TWIN-LINKED]) -> " + total;
                std::string dice;
                for (const core::WoundReroll& r : x.rerolls) {
                    dice += (dice.empty() ? "" : ", ") + wound_roll(r.before) + " -> " + wound_roll(r.after);
                }
                return "Wound re-rolls ([TWIN-LINKED]): " + dice + " -> " + total;
            } else if constexpr (std::is_same_v<T, ev::AttackDiceRolled>) {
                // 04.03, D-069: each model's random A, its bonus dice added after.
                std::string rolls;
                for (const core::AttackDiceRoll& r : x.rolls) {
                    rolls += (rolls.empty() ? "" : "; ") + model(r.model) + " " +
                             (r.attacks.is_fixed() ? "A " + std::to_string(r.roll.value)
                                                   : characteristic_roll_text(r.attacks, r.roll));
                    // M102 (D-104): a random [RAPID FIRE] X, "[RAPID FIRE] rolled 3 -> +2".
                    if (r.rapid_fire) {
                        rolls += ", [RAPID FIRE] rolled " + ints(r.rapid_fire->dice) + " -> +" +
                                 std::to_string(r.rapid_fire->value);
                    }
                    if (r.bonus > 0) rolls += ", +" + std::to_string(r.bonus);
                    if (r.bonus > 0 || r.rapid_fire) rolls += " = " + std::to_string(r.total());
                }
                return "Attack dice (group " + std::to_string(x.batch + 1) + ", random A): " + rolls + " -> " +
                       std::to_string(x.attack_dice) + " attack dice";
            } else if constexpr (std::is_same_v<T, ev::DeploymentStarted>) {
                return "Deployment starts: " + side(x.first) + " sets up first, then the sides alternate";
            } else if constexpr (std::is_same_v<T, ev::UnitSetUp>) {
                return side(x.side) + " sets up " + unit(x.unit);
            } else if constexpr (std::is_same_v<T, ev::UnitNotSetUp>) {
                return side(x.side) + " can't set up " + unit(x.unit) +
                       ": no legal spot is left, so it counts as destroyed";
            } else if constexpr (std::is_same_v<T, ev::ObjectiveControlChanged>) {
                // 14.02: "Side A takes control of Centre (OC 4 to 2)", or "Centre is no longer controlled (OC 2 each)".
                const std::string a = std::to_string(x.levels[0]);
                const std::string b = std::to_string(x.levels[1]);
                if (!x.controller) {
                    return x.name + " is no longer controlled (OC " +
                           (x.levels[0] == x.levels[1] ? a + " each" : "Side A " + a + ", Side B " + b) + ")";
                }
                const std::size_t w = core::side_index(*x.controller);
                return side(*x.controller) + " takes control of " + x.name + " (OC " + std::to_string(x.levels[w]) +
                       " to " + std::to_string(x.levels[1 - w]) + ")";
            } else if constexpr (std::is_same_v<T, ev::AttacksRetargeted>) {
                // 04.03.03 (D-093): "Intercessor Squad selects new targets for 3 weapons: Termagants (12 attack dice)".
                std::string text = unit(x.attacker) + " selects new targets for " + std::to_string(x.retargets.size()) +
                                   " weapon" + (x.retargets.size() == 1 ? "" : "s") + ":";
                for (std::size_t i = 0; i < x.batches.size(); ++i) {
                    text += (i == 0 ? " " : ", ") + unit(x.batches[i].target) + " (" +
                            attack_count_text(x.batches[i].attack_dice, x.batches[i].random_attacks) + " attack dice)";
                }
                return text;
            } else if constexpr (std::is_same_v<T, ev::VictoryPointsScored>) {
                return side(x.side) + " scores " + std::to_string(x.vp) + " VP for holding " + x.name + " (" +
                       std::to_string(x.total) + " objective VP)";
            } else if constexpr (std::is_same_v<T, ev::DamageRolled>) {
                // D-096: "Damage roll for model 4 of unit 2: D6 -> 5 = 5".
                return "Damage roll for " + model(x.model) + " of " + unit(x.target) + ": " +
                       characteristic_roll_text(x.damage, x.roll);
            } else if constexpr (std::is_same_v<T, ev::StratagemUsed>) {
                // D-096: "Side A uses Command Re-roll on unit 1: 1 CP (2 CP left)". D-097: Heroic Intervention's mode,
                // "Side B uses Heroic Intervention (Into the Fray) on unit 3: 2 CP (1 CP left)".
                // M149 (D-151): a faction stratagem by its name, its further targets, and a 15.01.01 cost change:
                // "Side B uses ENDLESS SWARM on unit 5 and unit 6: 0 CP with Will of the Hive Mind (1 CP left)".
                const std::string mode =
                    x.mode ? " (" + std::string(core::stratagem_mode_name(*x.mode)) + ")" : std::string();
                std::string on = unit(x.unit);
                for (const core::UnitId u : x.also) on += " and " + unit(u);
                return side(x.side) + " uses " + (x.name.empty() ? std::string(core::stratagem_name(x.stratagem)) : x.name) +
                       mode + " on " + on + ": " + std::to_string(x.cost) + " CP" +
                       (x.discount.empty() ? std::string() : " with " + x.discount) + " (" + std::to_string(x.cp_left) +
                       " CP left)";
            } else if constexpr (std::is_same_v<T, ev::DiceRerolled>) {
                // D-096: "Re-roll: 1 -> 5; Hit rolls (batch 0): ...".
                std::string changed;
                for (std::size_t i = 0; i < x.before.size() && i < x.after.size(); ++i) {
                    if (x.before[i] == x.after[i] && x.die && i != *x.die) continue;
                    changed += (changed.empty() ? "" : ", ") + std::to_string(x.before[i]) + " -> " +
                               std::to_string(x.after[i]);
                }
                return "Re-roll (" + std::string(core::roll_kind_name(x.roll)) + "): " + changed + "; " +
                       std::visit([](const auto& r) { return body(core::GameEvent{r}); }, x.result);
            } else if constexpr (std::is_same_v<T, ev::BattleShockPassedAutomatically>) {
                return "Battle-shock roll for " + unit(x.unit) + ": passed automatically (no dice rolled)";
            } else if constexpr (std::is_same_v<T, ev::ModelAndEnemySelected>) {
                // D-099 (M97): "Explosives: model 3 of unit 1 selects unit 2".
                return std::string(core::stratagem_name(x.stratagem)) + ": " + model(x.model) + " of " + unit(x.unit) +
                       " selects " + unit(x.enemy);
            } else if constexpr (std::is_same_v<T, ev::StratagemDiceRolled>) {
                // D-099: "Explosives dice: 4 1 6 2 5 3 -> 3 mortal wounds on unit 2 (each 4+)"; Crushing Impact's 5+s on
                // the enemy unit and 1s on its own unit, each at most 6.
                const auto wounds = [](int n) { return std::to_string(n) + " mortal wound" + (n == 1 ? "" : "s"); };
                std::string text = std::string(core::stratagem_name(x.stratagem)) + " dice: " + ints(x.dice) + " -> ";
                if (x.stratagem == core::Stratagem::Explosives) {
                    return text + wounds(x.enemy_mortal_wounds) + " on " + unit(x.enemy) + " (each 4+)";
                }
                return text + wounds(x.enemy_mortal_wounds) + " on " + unit(x.enemy) + " (each 5+), " +
                       wounds(x.unit_mortal_wounds) + " on " + unit(x.unit) + " (each 1; at most 6 per unit)";
            } else if constexpr (std::is_same_v<T, ev::PrecisionGroupSelected>) {
                // M101 (D-103): "Precision: unit 1 selects model 12 of unit 4" / "... selects no CHARACTER of unit 4".
                if (!x.character) return "Precision: " + unit(x.attacker) + " selects no CHARACTER of " + unit(x.target);
                return "Precision: " + unit(x.attacker) + " selects " + model(*x.character) + " of " + unit(x.target);
            } else if constexpr (std::is_same_v<T, ev::SustainedHitsRolled>) {
                // M102 (D-104): "Sustained hits (group 1, [SUSTAINED HITS D3]): 2[3], 3[6] -> 5 additional hits".
                std::string rolls;
                for (const core::CharacteristicRoll& r : x.rolls) {
                    std::string one = characteristic_roll_text(x.x, r);
                    rolls += (rolls.empty() ? "" : "; ") + one.substr(one.find("-> ") + 3);
                }
                return "Sustained hits (group " + std::to_string(x.batch + 1) + ", [SUSTAINED HITS " +
                       core::to_string(x.x) + "]): " + rolls + " -> " + std::to_string(x.sustained_hits) +
                       " additional hit" + (x.sustained_hits == 1 ? "" : "s");
            } else if constexpr (std::is_same_v<T, ev::AutomaticWoundsChosen>) {
                // M102 (D-104): "Lethal Hits: unit 2 takes 1 of 2 critical hits as automatic wounds".
                return "Lethal Hits: " + unit(x.attacker) + " takes " + std::to_string(x.automatic) + " of " +
                       std::to_string(x.critical_hits) + " critical hit" + (x.critical_hits == 1 ? "" : "s") +
                       " as automatic wounds (the rest roll to wound)";
            } else if constexpr (std::is_same_v<T, ev::MeleeAttacksRolled>) {
                // M102 (D-104): "Attack dice (random A, before targets): model 3 Hideous mutations D6+2 -> 4+2 = 6".
                std::string rolls;
                for (const core::MeleeRandomAttacks& r : x.rolls) {
                    rolls += (rolls.empty() ? "" : "; ") + model(r.weapon.model) + " " +
                             (r.roll ? characteristic_roll_text(r.attacks, *r.roll) : core::to_string(r.attacks));
                }
                return "Attack dice of " + unit(x.unit) + " (random A, before selecting targets): " + rolls;
            } else if constexpr (std::is_same_v<T, ev::DevastatingWoundsInflicted>) {
                // M99 (D-101): "Devastating Wounds on unit 2: 3 mortal wounds on model 7 (destroyed); 1 critical wound
                // lost".
                std::string steps;
                for (const auto& s : x.result.steps) {
                    steps += (steps.empty() ? "" : ", ") + std::to_string(s.damage.damage) + " mortal wound" +
                             (s.damage.damage == 1 ? "" : "s") +
                             (s.damage_roll ? " (rolled " + ints(s.damage_roll->dice) + ")" : std::string()) + " on " +
                             model(s.damage.model) + (s.damage.destroyed ? " (destroyed)" : "");
                }
                const int lost = x.result.critical_wounds_lost;
                std::vector<const core::DamageResult*> results;
                for (const auto& s : x.result.steps) results.push_back(&s.damage);
                return "Devastating Wounds on " + unit(x.target) + ": " + (steps.empty() ? "none inflicted" : steps) +
                       (lost > 0 ? "; " + std::to_string(lost) + " critical wound" + (lost == 1 ? "" : "s") + " lost"
                                 : std::string()) +
                       not_lost_text(results);
            } else if constexpr (std::is_same_v<T, ev::FeelNoPainRolled>) {
                // M104 (D-106): "Feel No Pain 5+ for model 7 of unit 3: 2 5 6 -> 2 not lost".
                int kept = 0;
                for (const int d : x.dice) kept += d >= x.x ? 1 : 0;
                return "Feel No Pain " + std::to_string(x.x) + "+ for " +
                       (x.model ? model(*x.model) + " of " : std::string("the mortal wounds on ")) + unit(x.unit) +
                       ": " + ints(x.dice) + " -> " + std::to_string(kept) + " not lost";
            } else if constexpr (std::is_same_v<T, ev::DeadlyDemiseRolled>) {
                // M104 (D-106): "Deadly Demise roll for model 9 of unit 10: 6 -> a deadly demise: unit 3, unit 4 within 6\"".
                std::string text = "Deadly Demise roll for " + model(x.model) + " of " + unit(x.unit) + ": " +
                                   std::to_string(x.roll) + " -> ";
                if (x.roll < x.need) {  // M204 (D-234): a rule's "on a N+ instead"
                    return text + "no deadly demise (needs a " + std::to_string(x.need) + (x.need < 6 ? "+)" : ")");
                }
                if (x.units.empty()) return text + "a deadly demise, but no unit is within 6\"";
                std::string units;
                for (const auto u : x.units) units += (units.empty() ? "" : ", ") + unit(u);
                return text + "a deadly demise: " + units + " within 6\"";
            } else if constexpr (std::is_same_v<T, ev::DeadlyDemiseSelected>) {
                return "Deadly Demise " + core::to_string(x.x) + " applies for " + model(x.model) + " of " +
                       unit(x.unit) + " (24.02)";
            } else if constexpr (std::is_same_v<T, ev::DeadlyDemiseWoundsRolled>) {
                // M104 (D-106): "Deadly demise mortal wounds (D6): unit 3 D6 -> 4 = 4; unit 4 D6 -> 2 = 2".
                std::string rolls;
                for (std::size_t i = 0; i < x.units.size() && i < x.rolls.size(); ++i) {
                    rolls += (rolls.empty() ? "" : "; ") + unit(x.units[i]) + " " +
                             characteristic_roll_text(x.x, x.rolls[i]);
                }
                return "Deadly demise mortal wounds (" + core::to_string(x.x) + ", one roll per unit): " + rolls;
            } else {
                return later_body(x);
            }
        },
        e);
}

}  // namespace

std::string characteristic_roll_text(const core::DiceExpr& expr, const core::CharacteristicRoll& roll) {
    std::string terms;
    for (const int face : roll.dice) {
        if (!terms.empty()) terms += '+';
        // 01.05: a D3 is a D6 halved, rounding up; the D6 is shown in brackets.
        terms += expr.sides == 3 ? std::to_string((face + 1) / 2) + "[" + std::to_string(face) + "]" : std::to_string(face);
    }
    if (expr.modifier > 0) terms += (terms.empty() ? "" : "+") + std::to_string(expr.modifier);
    return core::to_string(expr) + " -> " + terms + " = " + std::to_string(roll.value);
}

std::string attack_count_text(int attack_dice, const std::vector<core::RandomAttackDice>& random) {
    int known = attack_dice;
    // M102 (D-104): a fixed A with a random [RAPID FIRE] X counts its A as known.
    for (const core::RandomAttackDice& r : random) known += r.bonus + (r.attacks.is_fixed() ? r.attacks.modifier : 0);
    std::string out = random.empty() || known > 0 ? std::to_string(known) : std::string();
    for (const core::RandomAttackDice& r : random) {
        if (!r.attacks.is_fixed()) out += (out.empty() ? "" : " + ") + core::to_string(r.attacks);
        if (r.rapid_fire) out += (out.empty() ? "" : " + ") + core::to_string(*r.rapid_fire);  // 24.30's random X
    }
    return out;
}

bool is_roll_event(const core::GameEvent& event) {
    if (const auto* r = std::get_if<ev::WoundRollsRerolled>(&event)) return !r->rerolls.empty();  // 24.38: dice re-rolled
    if (std::holds_alternative<ev::AttackDiceRolled>(event)) return true;  // D-069: a random A
    // M102 (D-104): a random [SUSTAINED HITS] X and a melee weapon's random A.
    if (std::holds_alternative<ev::SustainedHitsRolled>(event) || std::holds_alternative<ev::MeleeAttacksRolled>(event)) {
        return true;
    }
    // D-096: a random D's damage rolls are DamageRolled events, one per attack (SavesResolved repeats them).
    return std::holds_alternative<ev::HitRollsMade>(event) || std::holds_alternative<ev::WoundRollsMade>(event) ||
           std::holds_alternative<ev::SaveRollsMade>(event) || std::holds_alternative<ev::AdvanceRolled>(event) ||
           std::holds_alternative<ev::ChargeRolled>(event) || std::holds_alternative<ev::HazardRollsMade>(event) ||
           std::holds_alternative<ev::BattleShockRolled>(event) || std::holds_alternative<ev::DamageRolled>(event) ||
           std::holds_alternative<ev::DiceRerolled>(event) ||
           std::holds_alternative<ev::RollChangedByRule>(event) ||  // D-149
           std::holds_alternative<ev::RuleTestTaken>(event) || std::holds_alternative<ev::RuleDiceRolled>(event) ||  // D-150
           std::holds_alternative<ev::BattleShockPassedAutomatically>(event) ||  // D-096
           std::holds_alternative<ev::StratagemDiceRolled>(event) ||            // D-099
           std::holds_alternative<ev::FeelNoPainRolled>(event) ||               // D-106
           std::holds_alternative<ev::DeadlyDemiseRolled>(event) || std::holds_alternative<ev::DeadlyDemiseWoundsRolled>(event);
}

std::string format_event(const core::GameEvent& event) {
    return "[" + std::string(core::event_rule(event)) + "] " + body(event);
}

}  // namespace wh40k::client
