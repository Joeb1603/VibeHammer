// D-095 (M94): engine-paced dice rolls. At every roll point the engine stops with a RollDice decision for the player
// who makes the roll; its one answer is action::RollDice with the same roll and unit. Each roll is made by the module
// whose action made it before M94 (movement, charge, command, attack flow), with the same dice and events, so answering
// every RollDice at once (roll_through: apply_action) plays exactly as before.

#include <stdexcept>
#include <string>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/secondaries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

namespace detail {

std::vector<GameAction> legal_for(const GameState&, const decision::RollDice& d) {
    return {action::RollDice{d.roll, d.unit}};
}

ValidationResult validate_details(const GameState& state, Side, const action::RollDice& a) {
    const auto& d = std::get<decision::RollDice>(state.pending->kind);
    if (a.roll != d.roll || a.unit != d.unit) {
        return ValidationResult::failure(std::string(decision_rule(state, *state.pending)) + ": waiting for " +
                                         describe(state, *state.pending) + ", not the " +
                                         std::string(roll_kind_name(a.roll)) + " roll for " + unit_label(a.unit));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::RollDice& a, DiceSource& dice, Events& events) {
    switch (a.roll) {
        case RollKind::Advance:
            make_advance_roll(state, dice, events);
            return;
        case RollKind::Charge:
            make_charge_roll(state, dice, events);
            return;
        case RollKind::BattleShock:
            make_owed_battle_shock_roll(state, dice, events);
            return;
        case RollKind::Hazard:
            // [HAZARDOUS] after a unit's attacks (24.15), or a Desperate Escape before its move (09.07). M111 (D-113): or
            // a Combat Disembark's (18.04) or an emergency disembark's (18.05), first (no attack is then in progress).
            if (current_disembark(state) != nullptr) {
                make_disembark_hazard_rolls(state, dice, events);
            } else if (state.flow.attack) {
                make_attack_roll(state, a.roll, dice, events);
            } else {
                make_desperate_escape_hazard_rolls(state, dice, events);
            }
            return;
        case RollKind::RandomAttacks:
        case RollKind::Hit:
        case RollKind::Wound:
        case RollKind::Save:
        case RollKind::Damage:
        case RollKind::SustainedHits:  // M102 (D-104)
            make_attack_roll(state, a.roll, dice, events);
            return;
        case RollKind::MeleeAttacks:  // M102 (D-104): before the Fight declaration (fight.cpp)
            make_melee_attacks_roll(state, dice, events);
            return;
        case RollKind::Explosives:
        case RollKind::CrushingImpact:
            make_effect_roll(state, dice, events);  // D-099: 15.05 / 15.06 step 3
            return;
        case RollKind::FeelNoPain:
            // D-106 (24.12): a set of mortal wounds' roll, or an attack's (05.04, 24.10).
            if (state.flow.feel_no_pain) {
                make_mortal_wounds_feel_no_pain_roll(state, dice, events);
            } else {
                make_attack_roll(state, a.roll, dice, events);
            }
            return;
        case RollKind::DeadlyDemise:
        case RollKind::DeadlyDemiseWounds:
            make_deadly_demise_roll(state, a.roll, dice, events);  // D-106 (24.08)
            return;
        case RollKind::Surge:
            make_surge_roll(state, dice, events);  // D-115 (21.02)
            return;
        case RollKind::Mobile:
            make_mobile_roll(state, dice, events);  // D-117 (24.35)
            return;
        case RollKind::RollOff:
            make_roll_off_roll(state, side, dice, events);  // D-128 (app 01.05.05)
            return;
        case RollKind::SecondaryDraw:
            make_secondary_draw(state, side, dice, events);  // D-129
            return;
        case RollKind::Reroll:
            make_mandatory_rerolls(state, dice, events);  // M147 (D-149): app 01.05.02
            return;
        case RollKind::RuleTest:  // M148 (D-150): a triggered rule's test, mortal wounds or roll
        case RollKind::RuleMortalWounds:
        case RollKind::RuleRoll:
            make_rule_roll(state, a.roll, dice, events);
            return;
        case RollKind::FightOnDeath:
            make_fight_on_death_roll(state, dice, events);  // M151 (D-153): app 05.04.05
            return;
        case RollKind::SetBackUp:
            make_set_back_up_roll(state, dice, events);  // M168b (D-175): a model set back up at the end of the phase
            return;
        case RollKind::FightMove:
            make_fight_move_roll(state, dice, events);  // M181 (D-198): a record's random pile-in or consolidation
            return;
    }
    throw std::logic_error("D-095: unknown roll");
}

void roll_through(GameState& state, DiceSource& dice, Events& events) {
    while (state.pending) {
        const Side side = state.pending->side;
        if (const auto* d = std::get_if<decision::RollDice>(&state.pending->kind)) {
            const action::RollDice a{d->roll, d->unit};
            state.pending.reset();
            apply_details(state, side, a, dice, events);  // as apply_in_place, without validating its own answer
        } else if (std::holds_alternative<decision::UseStratagems>(state.pending->kind)) {
            state.pending.reset();
            apply_details(state, side, action::DeclineStratagems{}, dice, events);  // D-096: every window declined
        } else {
            return;
        }
        advance(state, dice, events);
    }
}

}  // namespace detail

std::optional<RollDiceInfo> roll_dice_info(const GameState& state) {
    if (!roll_pending(state)) return std::nullopt;
    return detail::describe_roll(state, std::get<decision::RollDice>(state.pending->kind), state.pending->side);
}

RollDiceInfo detail::describe_roll(const GameState& state, const decision::RollDice& d, Side roller) {
    RollDiceInfo info;
    info.roll = d.roll;
    info.unit = d.unit;
    info.roller = roller;
    info.expression = "D6";
    switch (d.roll) {
        case RollKind::Advance:
            info.dice = 1;  // 09.06: a D6
            break;
        case RollKind::Charge:
        case RollKind::BattleShock:
            info.dice = 2;  // 11.02 / 01.07: 2D6
            info.expression = "2D6";
            if (const Unit* u = find_unit_anywhere(state, d.unit); u != nullptr && d.roll == RollKind::BattleShock) {
                info.need = leadership_target(state, *u);  // 01.06 (M146, D-148: the Ld in play)
                if (battle_shock_dice(state, *u) == 3) {  // M146 (D-148): Synapse's 3D6
                    info.dice = 3;
                    info.expression = "3D6";
                }
            }
            break;
        case RollKind::Hazard:
            if (current_disembark(state) != nullptr) {
                // D-113: 18.04 Combat / 18.05: a hazard roll for each model of the embarked unit.
                if (const Unit* u = find_unit_anywhere(state, d.unit)) info.dice = static_cast<int>(u->models.size());
            } else if (state.flow.attack) {
                detail::describe_attack_roll(state, d.roll, info);
            } else if (const Unit* u = state.find_unit(d.unit)) {
                info.dice = desperate_escape_dice(state, *u);  // 09.07: one hazard roll per model (M160, D-166: not passed)
            }
            break;
        case RollKind::RandomAttacks:
        case RollKind::Hit:
        case RollKind::Wound:
        case RollKind::Save:
        case RollKind::Damage:
        case RollKind::SustainedHits:  // M102 (D-104)
            detail::describe_attack_roll(state, d.roll, info);
            break;
        case RollKind::MeleeAttacks:  // M102 (D-104): each selected weapon's A, in order
            info.dice = detail::melee_attacks_dice(state);
            if (state.flow.fight && !state.flow.fight->random_attacks.empty()) {
                info.expression = to_string(state.flow.fight->random_attacks.front().attacks);
            }
            break;
        case RollKind::Explosives:
        case RollKind::CrushingImpact:
            detail::describe_effect_roll(state, info);  // D-099: six D6, or D6 per T; each a D6
            break;
        case RollKind::FeelNoPain:
            // D-106 (24.12): a D6 per wound the model would lose, each X+ not lost.
            if (state.flow.feel_no_pain) {
                info.dice = state.flow.feel_no_pain->mortal_wounds;
                if (const Unit* u = find_unit_anywhere(state, d.unit)) {
                    // D-113; D-144 follow-up: 06.02; M148 (D-150): 22.03's psychic attacks
                    info.need = unit_feel_no_pain(state, *u, WoundOrigin{true, state.flow.feel_no_pain->psychic});
                }
            } else {
                detail::describe_attack_roll(state, d.roll, info);
            }
            break;
        case RollKind::DeadlyDemise:
        case RollKind::DeadlyDemiseWounds:
            detail::describe_deadly_demise_roll(state, d.roll, info);  // D-106 (24.08)
            break;
        case RollKind::Surge:
            detail::describe_surge_roll(state, info);  // D-115 (21.02): the rule's distance
            break;
        case RollKind::Mobile:
            info.dice = 1;  // D-117 (24.35): one D6, on a 1 the unit is battle-shocked
            // M160 (D-166, M2): or a record's, after its move passed a taller terrain feature.
            if (state.flow.mobile_rule) info.rule = record_name(state, *state.flow.mobile_rule);
            break;
        case RollKind::RollOff:
            info.dice = 1;  // D-128 (app 01.05.05): one D6 each, the highest wins
            break;
        case RollKind::SecondaryDraw:
            // D-129: the dice of one draw from the cards left (a value past the last whole multiple is rolled again).
            info.dice = secondary_draw_dice(secondary_hand(state, state.pending->side)->deck.size());
            break;
        case RollKind::Reroll:
            detail::describe_mandatory_rerolls(state, info);  // M147 (D-149): the records' re-rolls of 1s
            break;
        case RollKind::RuleTest:  // M148 (D-150)
        case RollKind::RuleMortalWounds:
        case RollKind::RuleRoll:
            detail::describe_rule_roll(state, info);
            break;
        case RollKind::FightOnDeath:
            detail::describe_fight_on_death_roll(state, info);  // M151 (D-153): one D6, its success the rule's
            break;
        case RollKind::SetBackUp:
            detail::describe_set_back_up_roll(state, info);  // M168b (D-175): one D6, its success the rule's
            break;
        case RollKind::FightMove:
            detail::describe_fight_move_roll(state, info);  // M181 (D-198): the record's dice (D3+3)
            break;
    }
    return info;
}

}  // namespace wh40k::core
