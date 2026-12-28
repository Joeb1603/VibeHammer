#pragma once

// M95 (D-096): the bot as it was before Command Re-roll went on by default: it plays no stratagem (its session declines
// every window for it). M106 (D-108): and makes no scout move (its session skips each), as before M106. The bot-game replays written before M95 and the per-game pins of older bots are played with it,
// so they stay as they were (as M91 pinned its keys at 0).

#include "bot.hpp"

namespace wh40k::test {

// M156 (D-162): the bot as it was before M156: no heading for a unit with nowhere to go (`purpose`) and its own losses
// counted in full (`aggression`). The per-game pins of the older bots are played with it. D-194: and no shape term
// (`ranks`), which every bot before M156 also lacked.
inline wh40k::ai::normal::MoveWeights without_m156(wh40k::ai::normal::MoveWeights w) {
    w.purpose = 0.0;
    w.aggression = 0.0;
    w.ranks = 0.0;
    return w;
}
inline wh40k::ai::BotConfig without_m156(wh40k::ai::BotConfig c = {}) {
    c.move = without_m156(c.move);
    return c;
}

inline wh40k::ai::BotConfig without_stratagems(wh40k::ai::BotConfig c = {}) {
    c.move.command_reroll = 0.0;
    c.move.insane_bravery = 0.0;
    c.move.fire_overwatch = 0.0;  // M96 (D-097): the opponent-turn stratagems too
    c.move.heroic_intervention = 0.0;
    c.move.counteroffensive = 0.0;
    c.move.explosives = 0.0;  // M97 (D-099): the own-turn stratagems too
    c.move.crushing_impact = 0.0;
    c.move.scout = 0.0;  // M106 (D-108): nor a scout move (on by default since M106; the older bots made none)
    return without_m156(c);
}

// M182b (D-202): the bot as it was at M181b in a game with army rules: batch 4.3's decisions by their first listed
// answers, the chooser's playouts making no fight move and counting only the units on the battlefield, the Pile In
// decision not weighed, the chooser unbounded. A game without army rules plays the same either way.
inline wh40k::ai::normal::MoveWeights without_m182b(wh40k::ai::normal::MoveWeights w) {
    w.rule_answers = 0.0;
    w.playout_moves = 0.0;
    w.playout_offboard = 0.0;
    w.pile_in_chooser = 0.0;
    w.chooser_budget = 0.0;
    return w;
}
inline wh40k::ai::BotConfig without_m182b(wh40k::ai::BotConfig c = {}) {
    c.move = without_m182b(c.move);
    return c;
}

// M211 (D-241): the bot as it was at M210 in a game with army rules: a target marker placed as any other marker and its
// missile valued by the one unit named, its odds without M203's facts of the attack, and a stratagem that unlocks targets
// weighed with the policy's own shot. A game without army rules plays the same either way.
inline wh40k::ai::normal::MoveWeights without_m211(wh40k::ai::normal::MoveWeights w) {
    w.attack_facts = 0.0;
    w.target_marker = 0.0;
    w.unlock_targets = 0.0;
    return w;
}
inline wh40k::ai::BotConfig without_m211(wh40k::ai::BotConfig c = {}) {
    c.move = without_m211(c.move);
    return c;
}

// M154 (D-156): the bot as it was before M154 in a game with army rules: it declines every record's optional use, faction
// stratagem and cost change, takes the first listed choice or selection, and its odds read the datasheets alone (M147-
// M153). A game without army rules plays the same either way.
inline wh40k::ai::BotConfig without_army_rule_play(wh40k::ai::BotConfig c = {}) {
    c.move.army_rule_odds = 0.0;
    c.move.rule_uses = 0.0;
    c.move.faction_stratagems = 0.0;
    c.move.stratagem_discounts = 0.0;
    c.move.rule_choices = 0.0;
    c.move.chooser_turn = 0.0;    // M169 (D-176): nor its turn horizon
    c.move.rule_positions = 0.0;  // M169 (D-176): nor the rules' positional answers (M168b's)
    c.move.orders = 0.0;          // M202 (D-232): nor Orders
    c.move = without_m182b(c.move);  // M182b (D-202): nor batch 4.3's
    c.move = without_m211(c.move);   // M211 (D-241): nor batch 4.5's
    return c;
}

// M169 (D-176): the bot as it was at M168b in a game with army rules: the chooser's playouts to the end of the phase,
// the rules' set-ups and markers at the engine's proposals and no rule's surge move.
inline wh40k::ai::BotConfig without_m169(wh40k::ai::BotConfig c = {}) {
    c.move.chooser_turn = 0.0;
    c.move.rule_positions = 0.0;
    c.move.stratagem_discounts = 0.0;  // M169 turned it on (D-176 section 6)
    return c;
}

// M156b (D-182): the bot as it was before M156b: card selections by the first listed answer, no card scored by where a
// unit stands, the objective plan reading only its own cards, and a shooting unit charging as any other. The pins of
// the mission-pack bot games written before M156b are played with it.
inline wh40k::ai::normal::MoveWeights without_d182(wh40k::ai::normal::MoveWeights w) {
    w.card_picks = 0.0;
    w.card_positions = 0.0;
    w.hold_denial = 0.0;
    w.shooter_charge = 0.0;
    return w;
}
inline wh40k::ai::BotConfig without_d182(wh40k::ai::BotConfig c = {}) {
    c.move = without_d182(c.move);
    return c;
}

// D-188 (M156d): the bot before the third playtest's card reading (a set's build-up, the end of the battle's scorings,
// holders kept out of the attack groups). Pins replays recorded before M156d.
inline wh40k::ai::normal::MoveWeights without_d188(wh40k::ai::normal::MoveWeights w) {
    w.set_build = 0.0;
    w.late_cards = 0.0;
    w.keep_holders = 0.0;
    return w;
}
inline wh40k::ai::BotConfig without_d188(wh40k::ai::BotConfig c = {}) {
    c.move = without_d188(c.move);
    return c;
}

// D-194: the bot before ranks (no shape term, no two-rank candidates beyond M43's). Pins the bot games recorded before.
inline wh40k::ai::normal::MoveWeights without_d194(wh40k::ai::normal::MoveWeights w) {
    w.ranks = 0.0;
    return w;
}
inline wh40k::ai::BotConfig without_d194(wh40k::ai::BotConfig c = {}) {
    c.move = without_d194(c.move);
    return c;
}

// D-296: the bot before a mission-pack game's pile-ins and consolidations counted the objectives.
inline wh40k::ai::normal::MoveWeights without_d296(wh40k::ai::normal::MoveWeights w) {
    w.mission_fight = 0.0;
    return w;
}

// D-293 (the playtest of 2026-12-26): the bot before it discarded dead secondary cards, counted the cards' VP for
// destroying a unit and weighed its charges' own losses as its move score does. Pins replays recorded before it.
inline wh40k::ai::normal::MoveWeights without_d293(wh40k::ai::normal::MoveWeights w) {
    w.kill_cards = 0.0;
    w.charge_aggression = 0.0;
    w.mission_actions = 0.0;
    w.mission_aggression = 0.0;
    w.mission_charge = 0.0;
    w = without_d296(w);
    return w;
}
inline wh40k::ai::BotConfig without_d293(wh40k::ai::BotConfig c = {}) {
    c.move = without_d293(c.move);
    return c;
}

}  // namespace wh40k::test
