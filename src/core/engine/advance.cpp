// The battle round -> turn -> phase -> step machine (07.01-07.03) and the D-007 game end.

#include <stdexcept>
#include <string>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/rules/secondaries.hpp"
#include "core/model/keywords.hpp"
#include "core/state/objectives.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

namespace {

// D-007; M110 (D-112, amends D-007): a side with a unit in strategic reserves is not wiped out (it will arrive, or be
// destroyed at the end of battle round 3).
bool side_has_models(const GameState& state, Side side) {
    for (const Unit& u : state.units) {
        if (u.side == side && !is_destroyed(u)) {
            return true;
        }
    }
    for (const Unit& u : state.reserves) {
        if (u.side == side) return true;
    }
    // M111 (D-113, amends D-007): nor is a side with a unit embarked within a TRANSPORT (it comes out with it).
    for (const EmbarkedUnit& e : state.embarked) {
        if (e.unit.side == side && !e.unit.models.empty()) return true;
    }
    return false;
}

void end_game(GameState& state, std::optional<Side> winner, std::string reason, Events& events,
              std::optional<PointsTally> points = std::nullopt, std::optional<VpTally> vp = std::nullopt) {
    state.result = GameResult{winner, reason, points, vp};
    state.flow.stage = Stage::GameOver;
    state.flow.activation.reset();
    state.flow.attack.reset();
    state.flow.move.reset();
    state.flow.charge.reset();
    state.flow.fight_sequence.reset();
    state.flow.fight.reset();
    state.flow.forced_fights.clear();
    state.flow.battle_shock_tests.clear();  // D-095
    state.flow.window.reset();              // D-096
    state.flow.reopen_window.reset();       // D-199 (W1): a window an effect closed opens no more
    state.flow.snap_shooter.reset();        // D-097
    state.flow.effect.reset();              // D-099
    state.flow.feel_no_pain.reset();        // D-106
    state.flow.deadly_demises.clear();      // D-106
    state.flow.fights_on_death.clear();     // D-153
    state.flow.fighting_dead.clear();
    state.flow.ingress.reset();             // D-112
    state.flow.ingress_marker.reset();      // D-187
    state.flow.embark.reset();              // D-113
    state.flow.embark_rule_in = 0;          // D-189
    state.flow.embark_rule.reset();         // D-234
    state.flow.embark_clears_charge.reset();
    state.flow.disembark.reset();
    state.flow.disembarked_move.reset();
    state.flow.emergency_disembarks.clear();
    state.flow.surges.clear();  // D-115
    state.flow.rule_queue.clear();  // D-150
    state.flow.rule_running.reset();
    state.flow.deferred_shooting.reset();
    state.flow.ended_move.reset();  // D-152
    state.flow.set_back_ups.clear();  // D-175
    state.flow.phase_end_rules_waiting = false;
    state.flow.rule_shooter.reset();
    state.flow.rule_shooters_next.clear();  // D-234
    end_firing_deck(state);
    state.pending.reset();
    events.push_back(event::GameOver{winner, std::move(reason), std::move(points), vp});
}

// D-076 (amends D-007): after the End of Battle Round step of the last battle round, with both sides on the
// battlefield, the side that destroyed more points wins; equal points is a draw. The totals compare exactly (one
// common denominator, so as integers).
void end_game_on_points(GameState& state, Events& events, const std::string& ended) {
    PointsTally tally = points_destroyed(state);
    const std::int64_t a = tally.destroyed[side_index(Side::A)];
    const std::int64_t b = tally.destroyed[side_index(Side::B)];
    const std::optional<Side> winner = a > b ? std::optional<Side>(Side::A)
                                     : b > a ? std::optional<Side>(Side::B)
                                             : std::nullopt;
    std::string reason = "D-076: battle round " + std::to_string(state.flow.battle_round) + " " + ended +
                         "; points destroyed: Side A " +
                         tally.display[side_index(Side::A)] + ", Side B " + tally.display[side_index(Side::B)] + "; ";
    reason += winner ? side_label(*winner) + " wins on points destroyed" : "equal points destroyed: the game is a draw";
    end_game(state, winner, std::move(reason), events, std::move(tally));
}

// D-084 (M86, amends D-076): after the End of Battle Round step of the last battle round, with both sides on the
// battlefield, the side with more victory points (objective VP + kill VP) wins; equal VP is decided by points
// destroyed (D-076, exactly); equal again is a draw.
void end_game_on_mission(GameState& state, Events& events, const std::string& ended) {
    PointsTally tally = points_destroyed(state);
    const VpTally vp = vp_tally(state);
    const std::size_t ia = side_index(Side::A);
    const std::size_t ib = side_index(Side::B);
    const bool cards = !state.mission->cards.empty();
    const auto side_vp = [&vp, cards](Side s) {
        const std::size_t i = side_index(s);
        return side_label(s) + " " + std::to_string(vp.total[i]) + " (" + std::to_string(vp.objectives[i]) +
               " objectives + " + std::to_string(vp.kills[i]) + " kills" +
               (cards ? " + " + std::to_string(vp.cards[i]) + " from mission cards" : std::string()) + ")";
    };
    std::string reason = "D-084: battle round " + std::to_string(state.flow.battle_round) + " " + ended +
                         "; victory points: " + side_vp(Side::A) + ", " +
                         side_vp(Side::B) + "; ";
    std::optional<Side> winner;
    if (is_mission_pack(state)) {
        // M126 (D-128, amends D-084): the Companion's step 14: the player with the most VP is the victor; tied, the
        // battle is a draw (no points tiebreak). Step 13: the battle ends after five battle rounds, whoever is left.
        reason = "D-128: the battle has ended after battle round " + std::to_string(state.flow.battle_round) +
                 "; victory points: " + side_vp(Side::A) + ", " + side_vp(Side::B) + "; ";
        if (vp.total[ia] != vp.total[ib]) {
            winner = vp.total[ia] > vp.total[ib] ? Side::A : Side::B;
            reason += side_label(*winner) + " is the victor (the most VP)";
        } else {
            reason += "equal victory points (" + std::to_string(vp.total[ia]) + " each): the battle is a draw";
        }
    } else if (vp.total[ia] != vp.total[ib]) {
        winner = vp.total[ia] > vp.total[ib] ? Side::A : Side::B;
        reason += side_label(*winner) + " wins on victory points";
    } else {
        const std::int64_t a = tally.destroyed[ia];
        const std::int64_t b = tally.destroyed[ib];
        reason += "equal victory points (" + std::to_string(vp.total[ia]) + " each); points destroyed: Side A " +
                  tally.display[ia] + ", Side B " + tally.display[ib] + "; ";
        if (a != b) {
            winner = a > b ? Side::A : Side::B;
            reason += side_label(*winner) + " wins on points destroyed";
        } else {
            reason += "equal points destroyed: the game is a draw";
        }
    }
    end_game(state, winner, std::move(reason), events, std::move(tally), vp);
}

// The end of the last battle round: decided by the scenario's result rule (D-076 points, D-084 the mission, D-007 a
// draw).
// M110 (D-112): `ended` says how the round ended (by default with both sides on the battlefield).
void end_game_as_last_round(GameState& state, Events& events,
                            const std::string& ended = "has ended with both sides on the battlefield") {
    if (state.result_rule == ResultRule::PointsDestroyed) {
        end_game_on_points(state, events, ended);
        return;
    }
    if (state.result_rule == ResultRule::Mission) {
        score_mission(state, ScoringMoment::EndOfBattle, events);  // M121 (D-123): the cards' end-of-battle rows
        end_game_on_mission(state, events, ended);
        return;
    }
    // D-007: the battle ends after battle round N with both sides on the battlefield.
    end_game(state, std::nullopt,
             "D-007: battle round " + std::to_string(state.flow.battle_round) + " " + ended + "; the game is a draw",
             events);
}

// D-007: if a side has no models on the battlefield, the game ends immediately (checked when no
// move or attack is in progress) and the other side wins.
bool end_game_if_side_wiped_out(GameState& state, Events& events) {
    // M126 (D-128, amends D-007): in a mission-pack game the battle ends after five battle rounds, even with no models
    // left (the Companion's step 13: "players continue to play out their turns until the battle ends").
    if (is_mission_pack(state)) return false;
    const bool a = side_has_models(state, Side::A);
    const bool b = side_has_models(state, Side::B);
    if (a && b) {
        return false;
    }
    if (!a && !b) {
        // M110 (D-112): both sides' last units destroyed in strategic reserves at once (20.03), or (D-183) in play (two
        // Deadly Demises, a rule's mortal wounds on both): the game ends at once, decided as after the last battle round.
        end_game_as_last_round(state, events,
                               state.flow.stage == Stage::EndOfBattleRound
                                   ? "has ended with neither side on the battlefield (their last units, in strategic "
                                     "reserves, were destroyed: 20.03, D-112)"
                                   : "was cut short: both sides lost their last models at once (D-183)");
        return true;
    }
    const Side winner = a ? Side::A : Side::B;
    end_game(state, winner,
             "D-007: " + side_label(opponent(winner)) + " has no models on the battlefield; " +
                 side_label(winner) + " wins",
             events);
    return true;
}

}  // namespace

void enter_stage(GameState& state, Stage stage, DiceSource& dice, Events& events) {
    state.flow.stage = stage;
    on_enter_stage(state, dice, events);
}

void next_stage(GameState& state, DiceSource& dice, Events& events) {
    const Stage current = state.flow.stage;
    on_leave_stage(state, events);
    switch (current) {
        case Stage::NotStarted:
        case Stage::GameOver:
            throw std::logic_error("next_stage: the game is not running");
        case Stage::Deploy:
            // D-081: every unit is handled; battle round 1 starts as D-003's start (Deploy is appended after GameOver,
            // so it has no "next stage in declaration order"). M106 (D-108): first the Resolve Pre-battle Abilities
            // step, if a unit can make a scout move. M126 (D-128): in a mission-pack game first the Companion's step 10
            // (step 9 Redeploy Units has no rule of ours to resolve).
            // M150 (D-152): step 9 Redeploy Units, with a rule of ours to resolve.
            after_deployment(state, dice, events);
            return;
        case Stage::Redeploy:
            after_redeploy(state, dice, events);  // M150 (D-152): every redeploy rule is resolved
            return;
        case Stage::DetermineRoles:
            // M126 (D-128): step 5 is done; step 8 deploys the armies (or, with nothing to set up, step 10 follows).
            // M127 (D-129): first step 6, with a secondary deck.
            if (has_secondaries(state)) {
                enter_stage(state, Stage::SelectSecondaries, dice, events);
                return;
            }
            if (state.undeployed.empty()) {
                after_deployment(state, dice, events);  // M150 (D-152): step 9 first, with a rule of ours
                return;
            }
            enter_stage(state, Stage::Deploy, dice, events);
            return;
        case Stage::SelectSecondaries:
            // M127 (D-129): step 6 is done; step 8 deploys the armies (or step 10 follows).
            if (state.undeployed.empty()) {
                after_deployment(state, dice, events);  // M150 (D-152)
                return;
            }
            enter_stage(state, Stage::Deploy, dice, events);
            return;
        case Stage::DetermineFirstTurn:
            // M126 (D-128): step 10 is done; step 11 Resolve Pre-battle Rules (D-108's step), then the battle.
            start_pre_battle_or_first_round(state, dice, events);
            return;
        case Stage::PreBattle:
            // D-108: every pre-battle ability is resolved; battle round 1 starts.
            state.flow.pre_battle.reset();
            start_first_battle_round(state, dice, events);
            return;
        case Stage::EndOfTurn:
            if (state.flow.turn_in_round == 0) {
                state.flow.turn_in_round = 1;  // 07.02: the opponent takes their turn
                enter_stage(state, Stage::StartOfTurn, dice, events);
            } else {
                enter_stage(state, Stage::EndOfBattleRound, dice, events);
            }
            return;
        case Stage::EndOfBattleRound:
            if (state.flow.battle_round >= state.battle_rounds) {
                end_game_as_last_round(state, events);
                return;
            }
            state.flow.battle_round += 1;  // 07.03: the next battle round starts
            state.flow.turn_in_round = 0;
            enter_stage(state, Stage::StartOfBattleRound, dice, events);
            return;
        default:
            // Every other stage is followed by the next one in declaration order.
            enter_stage(state, static_cast<Stage>(static_cast<int>(current) + 1), dice, events);
            return;
    }
}

void advance(GameState& state, DiceSource& dice, Events& events) {
    state.pending.reset();
    for (int guard = 0; guard < 100000; ++guard) {
        if (state.flow.stage == Stage::GameOver || state.flow.stage == Stage::NotStarted) {
            return;
        }
        if (!state.flow.rule_shooter && !state.flow.rule_shooters_next.empty() && !state.flow.attack) {
            // M204 (D-234, SD1): the next unit a rule lets shoot, the one before it done.
            state.flow.rule_shooter = std::move(state.flow.rule_shooters_next.front());
            state.flow.rule_shooters_next.erase(state.flow.rule_shooters_next.begin());
        }
        if (state.flow.window) {
            // D-096: an open window waits for its side first; nothing else moves on until it closes.
            state.pending = window_decision(state);
            return;
        }
        if (state.flow.feel_no_pain) {
            // M168b (D-175): the moment "when ... suffers a mortal wound" first (Catalytic Biofortification).
            if (mortal_wounds_moment(state, events)) continue;
            // D-106: 24.12 for a set of mortal wounds: its roll comes before anything else moves on.
            state.pending = feel_no_pain_decision(state);
            return;
        }
        if (current_disembark(state) != nullptr && !disembark_waits_for_rules(state)) {
            // D-113: a disembark move (18.04), or an emergency disembark once no attack is in progress and before any
            // deadly demise (24.08's example). M174b (D-189): after the rules triggered as its unit was selected to move.
            if (auto d = disembark_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            disembark_progress(state, events);
            continue;
        }
        if (fight_on_death_in_progress(state)) {
            // M151 (D-153): app 05.04.05's D6 for each model destroyed under a fight-on-death rule, after the attacks.
            if (auto d = fight_on_death_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            fight_on_death_without_roll(state, events);  // M159 (D-165, T13)
            continue;
        }
        // M168 (D-174): a deadly_demise moment's stratagems are offered before the D6 (Detonator), and its window and
        // rules resolve first.
        if (deadly_demise_in_progress(state) && offer_deadly_demise(state, events)) continue;
        if (deadly_demise_in_progress(state) && !deadly_demise_waits_for_rules(state)) {
            // D-106: 24.08, once the attacking unit's attacks (if any) are resolved (app 05.04.04); then D-007 (below).
            if (auto d = deadly_demise_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            deadly_demise_progress(state, events);
            continue;
        }
        if (state.flow.snap_shooter) {
            // D-097: 15.08 Fire Overwatch's unit now shoots using snap shooting (15.09).
            state.pending = snap_shoot_decision(state);
            return;
        }
        if (state.flow.ingress) {
            // D-112 (M110): 15.07 Rapid Ingress's unit now makes its ingress move (20.04).
            state.pending = ingress_decision(state);
            return;
        }
        if (state.flow.effect) {
            // D-099 (M97): 15.05 Explosives' or 15.06 Crushing Impact's effect runs to its end; then D-007 (below).
            if (auto d = effect_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            effect_progress(state, events);
            continue;
        }
        if (triggered_rules_pending(state)) {
            // M148 (D-150): the records' triggered rules, in 01.03.02's order, once no attack is in progress (05.04.04);
            // then a shooting unit's attacks set aside for them (D-007 first: a side wiped out ends the game).
            if (state.flow.stage != Stage::Redeploy && !state.flow.activation && end_game_if_side_wiped_out(state, events)) {
                return;  // M150 (D-152): not while units are redeployed, before the battle (as D-081)
            }
            if (auto d = triggered_rule_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            triggered_rule_progress(state, events);
            continue;
        }
        const bool rule_attacks = state.flow.attack && state.flow.rule_shooter &&
                                  state.flow.attack->attacker == state.flow.rule_shooter->unit;
        if (state.flow.rule_shooter && !rule_attacks) {
            // M168b (D-175): a rule's unit shoots now, once its rule is resolved "as if it were your Shooting phase" (Guns
            // Blazing); once its attacks have begun, the rule's shooting lasts until they are resolved.
            if (auto d = rule_shoot_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            const RuleShooting lapsed = *state.flow.rule_shooter;
            state.flow.rule_shooter.reset();
            // M204 (D-234, SD1): a shoot on death that can't shoot: its models kept in play are removed now.
            if (!lapsed.models.empty()) remove_fighting_dead(state, lapsed.unit, events);
            continue;
        }
        if (surge_offer_pending(state)) {
            // M113 (D-115): 21.01: once the attacking unit's attacks and their own rules are resolved, each surge move
            // they triggered, in turn (D-007 first: a side wiped out ends the game).
            if (!state.flow.activation && end_game_if_side_wiped_out(state, events)) return;
            if (offer_surge_moment(state, events)) continue;  // M168b (D-175): "just before ... makes a surge move"
            if (auto d = surge_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            surge_progress(state, events);  // the offer lapses (21.02 ELIGIBLE IF)
            continue;
        }
        if (state.flow.stage == Stage::Redeploy) {
            // M150 (D-152): no wipe-out check before battle round 1 (as D-081); its rules ran (above).
            next_stage(state, dice, events);
            continue;
        }
        if (state.flow.stage == Stage::Deploy) {
            // D-081 (amends D-007): no wipe-out check while the armies are set up (no side has all of its units on the
            // battlefield yet); it applies again from battle round 1.
            if (auto d = deploy_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            next_stage(state, dice, events);
            continue;
        }
        if (state.flow.stage == Stage::DetermineRoles || state.flow.stage == Stage::DetermineFirstTurn) {
            // M126 (D-128): the mission sequence's roll-offs, before the battle (no wipe-out check).
            if (auto d = roll_off_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            next_stage(state, dice, events);
            continue;
        }
        if (state.flow.stage == Stage::SelectSecondaries) {
            // M127 (D-129): step 6, each player's choice (no wipe-out check before the battle).
            if (auto d = secondary_choice_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            next_stage(state, dice, events);
            continue;
        }
        if (state.flow.stage == Stage::PreBattle) {
            // D-108 (amends D-007 as D-081 did): no wipe-out check before battle round 1. A scout move runs through the
            // MoveModels sub-machine; between them the next side resolves a unit's pre-battle ability.
            if (state.flow.move) {
                if (auto d = move_decision(state)) {
                    state.pending = std::move(d);
                    return;
                }
                move_progress(state, dice, events);
                continue;
            }
            if (auto d = pre_battle_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            next_stage(state, dice, events);
            continue;
        }
        if (state.flow.embark_clears_charge) {
            // M204 (D-234, EM1): a charge target's embark as the charge's targets were selected (HASTY EXTRACTION),
            // before the charging unit moves.
            state.pending = embark_decision(state);
            return;
        }
        if (state.flow.attack) {
            if (auto d = attack_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            attack_progress(state, dice, events);
            continue;
        }
        if (state.flow.move) {
            if (auto d = move_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            move_progress(state, dice, events);
            continue;
        }
        if (state.flow.charge) {
            state.pending = charge_decision(state);  // 11.04 Before Moving: always the player's choice
            return;
        }
        if (state.flow.fight) {
            if (auto d = fight_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            fight_progress(state, events);
            continue;
        }
        // D-007 first: a wipe-out ends the game at once, even with forced fights (12.08) still to select.
        if (!state.flow.activation && end_game_if_side_wiped_out(state, events)) {
            return;
        }
        if (!state.flow.forced_fights.empty()) {
            if (drop_impossible_forced_fights(state, events)) continue;  // D-183
            state.pending = forced_fight_decision(state);  // 12.08: the opponent selects each unit
            return;
        }
        if (!state.flow.activation && end_game_if_side_wiped_out(state, events)) {
            return;
        }
        if (state.flow.ended_move && !move_end_decision_pending(state)) {
            // M150 (D-152): a move ended in the Movement phase: its ends_move rules, once its After Moving decisions are
            // made (24.35's D6, 09.07's battle-shock roll, 18.02's Embark).
            fire_move_ended(state, events);
            continue;
        }
        if (set_back_up_pending(state)) {
            // M168b (D-175): a model set back up at the end of the phase (Chirurgeon, Delightful Agonies): its D6.
            if (auto d = set_back_up_decision(state)) {
                state.pending = std::move(d);
                return;
            }
            set_back_up_lapses(state);
            continue;
        }
        if (state.flow.phase_end_rules_waiting) {
            // M168b (D-175, Codex review): the set back up rolls are made; the end of the phase's other rules now.
            state.flow.phase_end_rules_waiting = false;
            end_of_phase_rules(state, events);
            continue;
        }
        if (state.flow.reopen_window) {
            // M181b (D-199, W1): the window a core stratagem's effect closed opens again for its sides now that the
            // effect is resolved (a second use there: D-192's known limit).
            StratagemWindow w = std::move(*state.flow.reopen_window);
            state.flow.reopen_window.reset();
            w.reopened = true;  // format 8 and older never met it (D-199: declined there)
            open_offer_window(state, std::move(w));
            continue;
        }
        if (auto d = stage_decision(state)) {
            state.pending = std::move(d);
            return;
        }
        if (fight_stage_progress(state, events)) {
            continue;
        }
        if (secondary_progress(state, events)) {
            continue;  // M127 (D-129): the End of Turn step's rules ran; its secondary missions' decisions follow
        }
        next_stage(state, dice, events);
    }
    throw std::logic_error("advance: the engine made no progress");
}

}  // namespace wh40k::core::detail
