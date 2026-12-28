#pragma once

// M43 (D-054): the Normal level's whole-turn score for a Movement-phase move (09.04-09.07): `score_move_plan` (cheap,
// for every candidate) and `refine_move_score` (from the state the engine leaves after the simulated move, for the few
// best). Both return the components separately.
//
// Value unit: shares of a unit's starting strength (value.hpp), our side positive. A ScoreLine follows both units'
// losses through a short horizon (this turn, the enemy's next turn, our next turn), cut at the game's end
// (turns_left, D-007), each volley scaled by its attacker's surviving fraction and capped at what is left of the
// target (as M42's Exchange):
// 1. Our shooting this turn from the end positions (each model's own gap to the closest enemy model decides range
//    and [RAPID FIRE] half range): [HEAVY] after Remain Stationary or a move of no more than 3" (24.16), [ASSAULT]
//    weapons only after an Advance (10.05), nothing after a Fall Back (09.07), [CLOSE-QUARTERS] while engaged
//    (10.06).
// 2. Our charge this turn (not after an Advance or a Fall Back, 09.06 / 09.07): P(the roll covers the gap to the
//    enemy model left closest after our shooting) x the charged line, else the hold line; a charge move is only
//    made when it beats holding, so the term is E[max(charge, hold)] - hold. The charged line: we fight first
//    (Fights First, 11.04), they reply; in their turn they stay (close-quarters shooting, they fight first, we
//    reply) or fall back, whichever is worse for us; in our next turn we shoot at close quarters and fight first.
// 3. The hold line: the enemy's turn, its reply worst for us of: stay ([HEAVY]), close to its half range, or close
//    by its M, then shoot and charge if its roll can cover the gap; Advance and shoot [ASSAULT] weapons; keep away
//    from us by its M (as far as the battlefield lets it) and shoot. Then our next turn's best of staying
//    ([HEAVY]), closing to our half range or closing by our M, then shooting and charging.
// 4. Time preference (game length, D-007: a wipe-out wins, surviving round 5 draws): a side that loses the
//    exchange (its best attacks against the enemy's, at half range and in melee) counts its own later losses less
//    (each half-turn later x (1 - delay x how much it is losing): it prefers to survive longer), and a side that
//    wins it counts the enemy's later losses less (it prefers to wipe the enemy out sooner).
// 5. Survival (game length again): a side losing the exchange adds survival x P(it survives the enemy's next turn)
//    (the exact distribution of models destroyed by the enemy's reply's shooting and, if it charges, its melee) x
//    how much it is losing x the game's progress (battle round / rounds): a surviving unit keeps its chance of
//    the draw. The enemy's reply is chosen with it.
// 6. Small terms: board-edge room (a unit backed against an edge can't keep away next turn: scaled by the
//    enemy's shooting threat) and coherency slack (models in groups of two or fewer, which lose a model to 03.03
//    whenever one of them is a casualty).
// Strategic knowledge (analysis::allowance_after) says what a hypothetical move allows; the live answer is the
// engine's, through refine_move_score on the simulated state (best_shooting, and charge_prospect's exact odds and
// engaged models per roll).
// D-066 (M56), several enemy units: the line above still follows the closest enemy unit ("the enemy"), and every
// other enemy unit adds (1) a target for our shooting this turn: the best unit to shoot is the one our shooting is
// worth most against (the closest one keeps a tie), and a unit we shoot replies with what is left of it; (2) its
// reply in its next turn, the worst for us of: stay and shoot ([HEAVY]), close to its half range and shoot, close by
// its M, shoot and charge if the roll covers the gap; a direct loss to our unit in the enemy's half-turn, and a
// factor on P(we survive). While we are engaged it can't shoot us (04.02) but may charge us (or fights us, if it is
// engaged with us). A unit engaged with another of our units does neither (04.02, 11.02). A side winning the
// exchange (playing for tempo) counts only an enemy unit that can reach no other of our units (its M plus its
// longest range: marginal exposure, otherwise its attacks go to one of our units whatever this move does); a side
// losing it (playing for the draw, D-007) counts one whenever this unit would be its closest target (D-010). With
// one enemy unit nothing is added: the score is M43's, term by term.
// D-077 (M68): shares are weighted by points (share_weight: only with points and a side of several unit types).
// Under the points tiebreak (D-076) there is no draw to play for and no wipe-out needed to win: the time preference
// is off (both discounts 1), the survival term counts only for its side's last unit, scaled by what surviving buys on
// the engine's exact points tally (a win 2, a draw 1, nothing when behind: (1 + R) times D-007's), and every side counts
// the other units' replies by marginal exposure. The hypothetical volleys apply 10.06's and 17.03's -1s and price
// [HAZARDOUS] (analysis::ShotContext); an engaged enemy MONSTER/VEHICLE may be shot (17.03) and still shoots
// (10.06), and a MONSTER/VEHICLE of ours can be shot while engaged (17.03).
// D-083 part 2 (M80): a unit that follows its group in the army plan (army_plan.hpp: it has partners, and the group's
// gain is at least MoveWeights::follow of its risk; under D-007 not while it loses its exchange with the focus) moves as
// a member of it. While some partner reaches the focus by our next turn (its arrival in the plan: the synchronised
// partners) the line follows the focus, and the enemy unit closest to it becomes one of the others; the synchronised
// partners' expected volleys on the focus this turn and in our next turn take it down on the line
// (ScoreLine::allies_hit: it replies weaker, and what is left of it caps our own hits), and its reply is shared: 1/k on
// this unit, k = 1 + the synchronised partners in its reach (it attacks one unit a phase). Until then the unit keeps its
// closest enemy unit's line (so it waits at the edge of the focus's reach for its partners). Two small terms
// (MoveWeights): approach, x the turns saved towards the focus beyond the line's horizon (where it scores about 0 for
// every move), and cohesion, x the gap to the nearest partner beyond 6". A unit that follows no group scores as before.

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "analysis/odds.hpp"
#include "analysis/terrain_sight.hpp"
#include "analysis/threat.hpp"
#include "core/geometry/coherency.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/rules/move_types.hpp"
#include "core/rules/shooting_types.hpp"
#include "core/state/game_state.hpp"
#include "normal/army_plan.hpp"
#include "normal/mission_actions.hpp"
#include "normal/mission_values.hpp"
#include "normal/objectives.hpp"
#include "normal/target_marker.hpp"
#include "normal/value.hpp"

namespace wh40k::ai::normal {

// Where the moving unit's models end, and how they got there (no rules: the engine checks the move itself).
struct PlannedEnd {
    core::MoveType type = core::MoveType::RemainStationary;  // Remain Stationary, Normal, Advance or Fall Back
    std::vector<core::Position> positions;                   // every model of the unit, in unit order
    float longest_path_mm = 0.0f;                            // 24.16 [HEAVY]: no model moved more than 3"
};

// The weights (M44 tunes them; the values used are recorded in D-054).
struct MoveWeights {
    double delay = 0.5;       // time preference: x how much a side wins or loses the exchange, per half-turn
    double survival = 1.0;    // x P(we survive the enemy's next turn) x how much we lose the exchange x game progress
    double edge = 0.05;       // x (1 - room / M) x the enemy's shooting rate on us
    double coherency = 0.05;  // x the share of our models in coherency groups of two or fewer
    // D-083 part 2 (M80): only for a unit that follows its group in the army plan (nothing for any other unit).
    double approach = 0.05;   // x the turns saved towards the focus beyond the line's horizon
    double cohesion = 0.005;  // x max(0, the gap to the nearest partner - 6"), per inch
    // a unit follows its group when the group's gain is at least this share of its risk (M83: 0.1, was 0.2)
    double follow = 0.1;
    // D-083 part 5 (M83): x the turns saved towards the closest enemy unit beyond the line's horizon, for a unit that
    // follows no group and whose reach (Move plus its longest range, at least 7") is no shorter than that unit's.
    double approach_alone = 0.05;
    // M87 (D-086), under a mission only (with both 0 a mission game plays exactly as before M87): x the VP rate
    // (vp_share) on the objective terms, the enemy scoring a move denies and ours it holds through the enemy's turn ...
    double objective = 1.0;
    // ... and x an area's value per scoring (VP x vp_share) x the turns saved towards the area the plan sends a unit
    // with no group to, beyond its Move.
    double objective_approach = 0.1;
    // ... and in the Shooting phase, x the enemy scorings the shooting helps deny (ShootingAim, shooting.hpp).
    double objective_fire = 0.0;
    // M89 (D-090), on a battlefield with terrain only (at 0 it plays exactly as before M89): how far the move score
    // believes what terrain does to its hypothetical shots (13.08 cover, 13.09 Hidden, 13.10 / 13.11 sight), 0 to 1:
    // each such rate is (1 - cover) x the terrain-blind rate + cover x the terrain rate. Above 0 the candidates also
    // take spots in cover, hidden spots and detours, and hand deployment prefers cover.
    double cover = 1.0;
    // M91 (D-092). Each key at 0 plays exactly as M90; nothing behind a key is computed while its gate is off. All five
    // default to 0: measured, none gained anything against the M90 bot (D-092's tables), so by the keep rule agreed with
    // the user none is on by default; each stays for tuning (arena --weights) and is tested.
    // On a battlefield with terrain (cover_on) only:
    // - the army plan rates its groups' shots with terrain (13.08 area cover where the target stands, and whether a
    //   shoot track that doesn't move sees its target now), 0 to 1, a blend as `cover`;
    double plan_terrain = 0.0;
    // - ShootingAim::reply (the enemy target's next-turn reply on our unit) with our unit's area cover and the target's
    //   sight of it, 0 to 1, a blend;
    double aim_terrain = 0.0;
    // - holding fire to stay hidden (13.09): 0 or 1. A unit that could hide where it ends is scored shooting and
    //   holding fire, the better kept (the move score), and a hidden unit holds fire in the Shooting phase when the
    //   move score prefers it.
    double hold_fire = 0.0;
    // Under a mission with `objective` above 0 only (x `objective`): the objective terms at a charge's end positions
    // (charged_value, hold_value), engaging an enemy unit that holds an area included ...
    double objective_charge = 0.0;
    // ... and in pile-ins and consolidations (their gain), in our turn and the enemy's.
    double objective_fight = 0.0;
    // M93 (D-094): 13.11.01 Gone to Ground in the enemy's reply (moved_visible): 0 or 1. At 1 a unit of ours hidden
    // with a Dense feature towards the enemy is taken as seen only within 12", not 15". On a battlefield with terrain
    // (cover_on) only. Default 0: measured +8 games in 400 against it off (under one standard deviation), so by the keep
    // rule (D-092) it is off and the bot plays as at M92.
    double gone_to_ground = 0.0;
    // M95 (D-096): the stratagems the bot plays (normal/stratagems.hpp), 0 or 1 each. With both at 0 its sessions decline
    // every window for it (BotConfig::plays_stratagems), so it plays exactly as at M94. Measured head-to-head (D-092's
    // procedure, 400 games against the bot playing none): Command Re-roll +44 games, so it is on by default; Insane
    // Bravery +8 (under one standard deviation), off.
    double command_reroll = 1.0;  // 15.02 Command Re-roll
    double insane_bravery = 0.0;  // 15.04 Insane Bravery
    // M96 (D-097): the opponent-turn stratagems (normal/stratagems.hpp), 0 or 1 each; the session declines a window that
    // offers only stratagems the bot doesn't play (BotConfig::declined_stratagems), so at 0 it never sees one. Measured
    // head-to-head (D-092's procedure, 400 games against the bot at M96's other defaults): Fire Overwatch +26 games, so
    // it is on by default; Heroic Intervention +2 and Counteroffensive +0 (under one standard deviation), off.
    double fire_overwatch = 1.0;       // 15.08 Fire Overwatch (with 15.09 snap shooting)
    double heroic_intervention = 0.0;  // 15.11 Heroic Intervention
    double counteroffensive = 0.0;     // 15.12 Counteroffensive
    // M97 (D-099): the own-turn stratagems that end in mortal wounds (normal/stratagems.hpp), 0 or 1 each, off until
    // measured. At 0 the session hides Explosives' answers from the bot (GameSession::legal_offered) and declines Crushing
    // Impact's window for it, so it never sees either.
    double explosives = 0.0;       // 15.05 Explosives
    double crushing_impact = 0.0;  // 15.06 Crushing Impact
    // M104 (D-106): 24.08 Deadly Demise in the target and charge choices, 0 or 1: the shooting aim's bonus and each
    // charge move's value add deadly_demise_value for the enemy units with the ability they are expected to destroy.
    // Off until measured better (D-092's keep rule).
    double deadly_demise = 0.0;
    // M106 (D-108), 0 or 1 each. `scout`: in the Resolve Pre-battle Abilities step the bot plans each of its units'
    // scout moves (24.32) with the Normal-move planner and makes one unless staying is its best spot, when its side
    // takes the first turn (scouting going second measured worse); at 0, or going second, its session skips every one
    // for it (the lowest unit id first, BotConfig::plays_scouts), so it never sees the step. Measured head-to-head
    // (D-092's procedure, 400 games on the terrain scenario): +34 games (217-183), so it is on by default.
    // `infiltrate`: the deployment heuristic (D-081, M77) also tries spots past the zone for a 24.20 Infiltrators unit
    // that isn't a long-range shooter; measured with the Genestealers as stand-in Infiltrators (the stock armies set up
    // by hand): -34 games (183-217), so it is off.
    double scout = 1.0;
    double infiltrate = 0.0;
    // M107 (D-109), 0 or 1: the bot's Muster Armies step (ai/attach_plan.hpp): before a custom battle it attaches each
    // leader and support unit its list leaves free to the eligible bodyguard with the most points (the arena's army and
    // random-armies runs, the client's bot side). At 0 its list plays as given. Measured head-to-head (D-092's procedure,
    // 400 games on the stock lists' custom battle): +52 games (226-174), so it is on by default.
    double attach = 1.0;
    // M109 (D-111), 0 or 1: the move score's objective terms read secured objectives (14.03, ObjectiveOutlook::secured):
    // one the enemy secured stays theirs on equal levels, one we secured stays ours, and an area the moving unit will
    // control at the end of this Movement phase counts as secured when it has a rule timed then. Only in a game whose
    // objectives can be secured (GameState::secure_rules; no shipped scenario has one), so at the defaults every
    // shipped game plays as at M108. Measured on the test-only objective scenario with a BATTLELINE rule: see D-111.
    double secured = 0.0;
    // M110 (D-112), 0 or 1 each. `reserves`: the bot's Muster step (ai/attach_plan.hpp, after `attach`) places each unit
    // of its list whose every model has 24.09 Deep Strike in strategic reserves (20.01), in list order, while the 50%
    // limit holds. `rapid_ingress`: in the End of Movement window it uses 15.07 Rapid Ingress on its unit in reserves
    // whose best arrival scores highest, when that scores above 0; at 0 its session declines the window for it. Measured
    // head-to-head on the stock lists' custom battle (D-112 part 10): `reserves` -30 games in 400; `rapid_ingress` never
    // used at the other defaults (Fire Overwatch, checked first, takes the window) and +2 in 100 with Fire Overwatch off.
    // So both are off. The bot brings any unit in reserves in by its ingress move whatever the keys (normal/reserves.hpp).
    double reserves = 0.0;
    double rapid_ingress = 0.0;
    // M111 (D-113), 0 or 1: riding in transports (normal/transports.hpp). At 0 a unit embarked within a TRANSPORT
    // disembarks at its first chance (Rapid after the TRANSPORT has moved, Tactical when it stays) and no unit embarks.
    // At 1 it stays embarked while its TRANSPORT is more than 12" from every enemy unit, and a unit that ends a move more
    // than 12" from every enemy unit embarks within a TRANSPORT it can. Measured head-to-head on the transport fixture
    // (D-113 part 12); on only if better. No shipped scenario, stock list or faction has a TRANSPORT.
    double ride = 0.0;
    // M112 (D-114), 0 or 1 each (normal/stratagems.hpp). `epic_challenge`: just after one of its CHARACTER units is
    // selected to fight, it uses 15.03 Epic Challenge on the CHARACTER model with the most melee attacks when an enemy
    // unit with a CHARACTER model it could pick out (a visible one in a unit of several allocation groups) is engaged
    // with the unit or within its overrun pile-in reach. `smokescreen`: at the start of the enemy's Shooting phase it uses
    // 15.10 Smokescreen on its SMOKE unit with the most points (itself and the units behind it). At 0 its session declines
    // the window for it, so it never sees one. Measured head-to-head (D-114 part 9); on only if better.
    double epic_challenge = 0.0;
    double smokescreen = 0.0;
    // M113 (D-115), 0 or 1 each (normal/flying.hpp). `take_to_the_skies`: a FLYING unit without Hover plans its normal
    // and fall-back moves both ways (on the ground, and taking to the skies: 2" less, its FLY models through models and
    // terrain) and keeps the better (with Hover it always takes to the skies, whatever the key). `surge`: a surge move
    // offered to it (21.01) is made at the closest enemy unit by the charge's auto move; at 0 every offer is declined.
    // Measured head-to-head (D-115 part 10); on only if better. No shipped datasheet has FLY or a surge rule.
    double take_to_the_skies = 0.0;
    double surge = 0.0;
    // M134 (D-136), 0 or 1: in a mission-pack game the objectives are valued by the VP the mission's cards give for
    // controlling them (normal/mission_values.hpp, through core's read-only scoring forecast) in the army plan's area
    // sets, the move score's objective terms and approach, and the shooting at holders: our cards' VP as this turn ends
    // (a term of its own, ObjectiveOutlook::next.ours_now), the opponent's then (denied), and ours and theirs as its next
    // turn ends (held through it). At 0 a mission-pack game plays as at M133 (D-084's per-objective VP: 0 there); any
    // other game plays the same either way. Measured head-to-head over the matrix (D-136).
    double mission_forecast = 1.0;
    // M154 (D-156), the bot for army rules. Each changes nothing in a game without army rules (no record in play), so
    // the identity set plays the same whatever they are. 0 or 1 each:
    // - `army_rule_odds`: the bot's hypothetical volleys, threat ranges and snapshots read the records in play
    //   (analysis::OddsCache::set_records: their attack effects, granted abilities, cover and A, Feel No Pain, the real
    //   24.39 Damaged, the state forms of T, Sv and M, a mandatory re-roll of 1s); at 0 they read the datasheets alone
    //   (M153's values).
    // - `rule_uses`: the chooser (normal/rule_chooser.hpp) answers a record's optional use (UseRule) in a window; at 0
    //   the bot declines every one (M147-M153).
    // - `faction_stratagems`: the chooser weighs the faction stratagems (a window's, the Shoot step's, the Consolidate
    //   step's); at 0 the bot uses none (M149-M153).
    // - `stratagem_discounts`: the chooser takes a 15.01.01 cost change with a stratagem it uses; at 0 never.
    // - `rule_choices`: the chooser answers a triggered rule's ChooseRuleOption and SelectRuleTargets; at 0 the first
    //   listed (M148-M153).
    // `rule_samples` (1 or more): the chooser's playouts per answer (common random numbers across the answers).
    // Measured head-to-head on the stock Incursion lists with army rules on (D-156, D-092's keep rule, 400 games each):
    // army_rule_odds +36, rule_uses +30, faction_stratagems +32 (on); stratagem_discounts +0, rule_choices +0 (off).
    // M169 (D-176 section 6) re-measured the last two with the turn horizon: stratagem_discounts +6 (on, by the user's
    // priority: the bot uses about a fifth more stratagems with it), rule_choices +2 (off, D-092).
    double army_rule_odds = 1.0;
    double rule_uses = 1.0;
    double faction_stratagems = 1.0;
    double stratagem_discounts = 1.0;
    double rule_choices = 0.0;
    double rule_samples = 8.0;
    // M169 (D-176), 0 or 1 each; like M154's, each changes nothing in a game without army rules.
    // - `chooser_turn`: the chooser's playouts (normal/rule_chooser.hpp) last to the end of the turn and through the
    //   next Command phase, not the phase: every unit that can shoots in them (each at the enemy unit most of its
    //   weapons can reach), and a rule's surge move is made (with `rule_positions` on), so a rule whose payoff comes
    //   later in the turn (Black Crusade at the start of the Movement phase, a choice at the start of the battle round)
    //   shows it.
    // - `rule_positions`: the army rules' positional answers (normal/rule_positions.hpp): a rule's set-up scored as an
    //   ingress move's arrival, a rule's marker farthest from the enemy, a rule's surge move made; at 0 the engine's
    //   proposals and no surge move, as M168b.
    // Measured with army rules on (D-176 section 6), and on by the user's priority (a bot that plays its army's rules,
    // D-162): neither measured clearly worse.
    double chooser_turn = 1.0;
    double rule_positions = 1.0;
    // M202 (D-232), 0 or 1: Astra Militarum's Orders (normal/orders.hpp): every rule that issues Orders used, each Order
    // to the unit that gains the most from it now, and to every other unit it can also be issued to; at 0 the window's
    // first answer (declining) and the first listed Order. On by the user's priority (a bot that plays its army's rules,
    // D-162); changes nothing in a game without Orders.
    double orders = 1.0;
    // M182b (D-202), the bot for batch 4.3, 0 or 1 each unless said; like M154's, each changes nothing in a game without
    // army rules.
    // - `rule_answers`: batch 4.3's positional answers and choices (normal/rule_answers.hpp): a rule's shooting made
    //   Normal where the engine offers it beside Snap, a TRANSPORT's assault disembark, a token set up anywhere, a
    //   surge move to an objective instead, an objective or a terrain feature chosen by its worth, a forced arrival
    //   at the engine's proposal; at 0 the first listed answers, as M181b.
    // - `playout_moves`: the chooser's playouts make the fight moves (a pile-in or a consolidation, of a rolled distance
    //   too) by the auto move (D-050), so a rule that lengthens one shows its worth; at 0 they are committed with no
    //   model moved (D-156).
    // - `playout_offboard`: the playouts' value counts a unit in Strategic Reserves or embarked at its wounds left, so a
    //   rule that takes a unit off the battlefield or brings one on is not priced as losing or gaining the whole unit;
    //   at 0 only the units on the battlefield count (D-156).
    // - `pile_in_chooser`: the chooser weighs the Pile In decision like the Consolidate decision (a pile_in_step
    //   stratagem, D-198 section 4: DEVOUT PUSH); at 0 the bot never uses one.
    // - `chooser_budget` (0 or more, unit-steps: a playout's steps times the units on the battlefield): the chooser's
    //   playouts at one decision share this much work (the PLAN's ruling 6): every answer is played out sample by
    //   sample in rounds, and no further round is started once the budget would be spent (two rounds at least), so a
    //   decision within it is taken exactly as unbounded; at 0 unbounded, as M169. 20,000 (D-202 section 5): the
    //   slowest decisions at Strike Force (large armies, many answers) play fewer rounds, the rest as before.
    double rule_answers = 1.0;
    double playout_moves = 1.0;
    double playout_offboard = 1.0;
    double pile_in_chooser = 1.0;
    double chooser_budget = 20000.0;
    // M156 (playtest item 6: the bot played to survive; measured in D-162), 0 or more each.
    // - `purpose`: a unit the army plan gives no group and no area set (and that the M83 lone approach skips, its closest
    //   enemy unit outreaching it) still heads somewhere: x the turns saved towards the closer, in turns, of its closest
    //   enemy unit (beyond its Move plus its attack's reach) and the nearest objective with VP its side doesn't control
    //   (beyond its Move; under objectives_on only), as approach_alone weighs the lone approach; not in the last battle
    //   round. Without it such a unit scored every move about 0
    //   beyond the line's horizon and drifted back (D-162's cause).
    // - `aggression`, 0 to 1: our unit's own losses on the move score's line count x (1 - aggression), the survival term
    //   x (1 - aggression), and the tie-break closes in unless the unit loses its exchange by more than it: the
    //   Aggressive preset (PLAN.md's Later list, bot personalities).
    // Measured (D-162, 400 games on the objective scenario against the M155 bot, D-092's procedure): 207-193 with both
    // on, and about half the idle unit-turns; on by default by the user's priority for this milestone (an active
    // opponent over a statistically stronger one, 2026-12-13), not D-092's 10-game margin.
    double purpose = 0.2;
    double aggression = 0.5;
    // D-182 (playtest 2: the bot's objective play), 0 or 1 each unless said; each changes nothing in a game without a
    // mission's cards (`shooter_charge`: outside a mission-pack game). Measured head-to-head in D-182.
    // - `card_picks`: a mission card's selection (SelectCardItems) by the scoring forecast of each listed answer
    //   (normal/card_picks.hpp); at 0 the first listed (D-124).
    // - `card_positions` (0 or more): the move score's card term: the VP the active cards (both players') would score
    //   for where the moving unit ends (Beacon, Behind Enemy Lines, Display of Might, ...: the rows that count units by
    //   where they stand, and a guard within range), x the VP rate x card_positions; at 0 none.
    // - `hold_denial` (0 or more): the army plan's area sets also count the opponent's VP for an area they hold through
    //   the enemy's turn (what the move score's objective terms already count), x hold_denial; at 0 our VP only (D-086).
    // - `shooter_charge`: a unit whose best shooting (at any enemy unit) is worth more than its fighting against the
    //   charge's target declares the charge only when it beats holding by more than that shooting; at 0 as before.
    double card_picks = 1.0;
    double card_positions = 1.0;
    // On by the user's standard of 2026-12-22 (D-186): a key that makes the bot play visibly better and better to
    // play against is on unless the arena shows it clearly weaker or slower (no arena win needed).
    double hold_denial = 1.0;
    double shooter_charge = 1.0;
    // D-188 (the third playtest: spoiling the opponent's mission), each changing nothing outside a mission-pack game's
    // cards (normal/mission_values.hpp's CardReading):
    // - `set_build` (0 or more): an objective not held is also worth its share of a set (every central objective, ...),
    //   ours and the opponent's, x set_build; at 0 one objective at a time (D-136).
    // - `late_cards` (0 or more): the end of the battle's scorings count too, x late_cards, in the area sets' values and
    //   the move score's card term (an end-of-battle row such as "no enemy units within your territory"); at 0 the
    //   scorings after this turn and the next only.
    // - `keep_holders` (0 or 1): a unit that alone holds an objective worth VP to either side is kept out of the attack
    //   groups (D-083), so the area sets (D-086) keep it there; at 0 as before.
    double set_build = 1.0;
    double late_cards = 0.5;
    double keep_holders = 1.0;
    // D-194 (the user's ask of 2026-12-24: ranks look better than a really long line), 0 or more: the move score's shape
    // term, - ranks x line_share (normal/formation_shape.hpp: 0 for two ranks or deeper facing the closest enemy unit, 1
    // for one long line) for a unit of five models or more not engaged after its move, so a line wins only where it
    // scores at least that much better; and above 0 the move's candidates also take two ranks wherever they took a
    // line abreast (beside a partner, on an objective area beyond the move, in and behind terrain). At 0 as before.
    double ranks = 0.05;
    // D-293, 0 or more: in a mission-pack game read from its cards, the VP the cards score for destroying an enemy unit
    // (core::kill_values: No Prisoners, Overwhelming Force, Bring It Down, a primary's kills, ...) count in the shooting
    // aim and the charges, x the chance the attack wipes it out, at the VP rate x kill_cards; at 0 as before.
    double kill_cards = 1.0;
    // D-293, 0 to 1: the charge decisions (declaring, the charge move, and the charge prospect the move score adds) count
    // our unit's own losses x (1 - charge_aggression x aggression), as the move score's line counts them since M156;
    // at 0 every loss counts whole there, as before.
    double charge_aggression = 1.0;
    // D-293, 0 or more: in a mission-pack game read from its cards, the bot performs the mission's actions
    // (normal/mission_actions.hpp): at the Shoot step an action worth more, at the VP rate x mission_actions, than its
    // unit's shooting and charge, and in the move score the best action open from where the unit ends; at 0 none.
    double mission_actions = 1.0;
    // D-293, 0 to 1 each: in a mission-pack game read from its cards the bot plays `aggression` at at least
    // mission_aggression and `objective_charge` at at least mission_charge (mission_weights): it goes for the VP and
    // counts the objective a charge ends on. At 0 the same weights as any other game.
    double mission_aggression = 1.0;
    double mission_charge = 1.0;
    // D-296: such a game is also played with `objective_fight` at at least mission_fight (0 to 1): a pile-in or a
    // consolidation is weighed with what it does to the objectives. At 0 as before.
    double mission_fight = 1.0;
    // M211 (D-241), the bot for batch 4.5, 0 or 1 each; like M154's, each changes nothing in a game without army rules.
    // - `attack_facts`: the hypothetical volleys (army_rule_odds) read what the engine decides at Select Targets for the
    //   records' effects: within half range, always so by a block, the benefit of cover, and the dice as gathered (a
    //   granted [RAPID FIRE], [BLAST] or [CLEAVE]); at 0 as M154.
    // - `target_marker`: a target marker and the missile fired at it ([PLASMA WARHEAD], normal/target_marker.hpp): the
    //   marker placed and moved where next turn's missile is worth most, with no weapon to shoot too; the missile's
    //   attacks counted at every unit within 6", our own against it, and the missile held for a better spot; its unit
    //   still when it is worth firing; units kept out of the 6". At 0 as M210.
    // - `unlock_targets`: at the Shoot step the chooser also weighs a stratagem that lets engaged enemy units be selected
    //   as targets ("targets_unengaged": CALLOUS SACRIFICE) on a unit other than the one that will shoot, with the best
    //   shot it opens; at 0 only on the shooting unit itself (as M210).
    double attack_facts = 1.0;
    double target_marker = 1.0;
    double unlock_targets = 1.0;
};

// D-293: `given` as the bot plays it in `state` (mission_aggression, mission_charge and mission_fight applied).
[[nodiscard]] MoveWeights mission_weights(const core::GameState& state, const MoveWeights& given);

// M87 (D-086): the objective terms are on: a mission, and an objective weight (objective, objective_approach or
// objective_fire) above 0.
[[nodiscard]] bool objectives_on(const core::GameState& state, const MoveWeights& weights);
// M91 (D-092): each new feature's gate (see MoveWeights).
[[nodiscard]] bool plan_terrain_on(const core::GameState& state, const MoveWeights& weights);
[[nodiscard]] bool aim_terrain_on(const core::GameState& state, const MoveWeights& weights);
[[nodiscard]] bool hold_fire_on(const core::GameState& state, const MoveWeights& weights);
[[nodiscard]] bool objective_charge_on(const core::GameState& state, const MoveWeights& weights);
[[nodiscard]] bool objective_fight_on(const core::GameState& state, const MoveWeights& weights);
// M89 (D-090): the terrain terms are on: the battlefield has terrain and the cover weight is above 0.
[[nodiscard]] bool cover_on(const core::GameState& state, const MoveWeights& weights);

struct MoveScore {
    // Components (unit shares, ours positive); total is their sum.
    double shoot_now = 0.0;  // our shooting this turn
    double charge = 0.0;     // what a charge this turn adds: E[max(charge, hold)] - hold
    double hold = 0.0;       // the rest of the horizon without our charge (the enemy's reply, our next turn)
    double edge = 0.0;
    double coherency = 0.0;
    double tie_break = 0.0;  // a side winning the exchange prefers to be closer, a losing side further (1e-5 per inch)
    double approach = 0.0;   // D-083 part 2 (M80): a unit with partners only
    double cohesion = 0.0;
    double objective = 0.0;  // M87 (D-086): the objective terms (the enemy scoring denied, ours held), under a mission
    double cards = 0.0;      // D-182 (card_positions): the cards' VP for where the unit ends, in shares
    double actions = 0.0;    // D-293 (mission_actions): the action the unit starts there instead of shooting and charging
    // D-293: the action's line was kept over one with a charge (p_charge is 0 then), so a refined score still has to price it.
    bool may_charge = false;
    double warhead = 0.0;    // M211 (D-241): 0 or less: within reach of a target marker whose missile may be fired
    double shape = 0.0;      // D-194 (ranks): - ranks x line_share, a unit of five models or more not engaged
    double total = 0.0;
    // What the reason says.
    float gap_mm = 0.0f;               // edge to edge, the closest pair after the move
    double p_charge = 0.0;             // our charge this turn (0: none possible)
    double p_enemy_charge = 0.0;       // the enemy's charge in its best reply
    double p_survive = 1.0;            // P(our unit survives the enemy's reply), from its volleys' distributions
    int half_range_models = 0;         // our models within half range of their longest weapon ([RAPID FIRE])
    bool in_enemy_half_range = false;  // within half the enemy's longest range
    std::string enemy_reply;           // its best reply: "stays and shoots", "closes and charges", ...
    bool refined = false;              // from the simulated state (refine_move_score)
    // M89 (D-090), under cover_on only (for the reason): the unit has the benefit of cover against the closest enemy
    // unit's reply where it stands, is hidden from it in its turn, or can't be seen by it from where it stands now.
    bool in_cover = false;
    bool hidden = false;
    bool unseen = false;
    // M91 (D-092): the plan would shoot this turn; it holds fire on purpose to stay hidden (13.09, hold_fire).
    bool shoots = false;
    bool holds_fire = false;
    // D-083 part 2 (M80), a unit that follows its group: its focus when the line follows it, and the share of the
    // focus's reply counted on it (1: it stands alone; 1/k: it shares the reply with k - 1 synced partners in its reach).
    std::optional<core::UnitId> focus;
    double reply_share = 1.0;
};

// Both units' losses through the horizon, valued with the time preference: their losses minus ours, each
// half-turn's losses weighted by the discount reached by then.
class ScoreLine {
public:
    // M156: `our_loss_weight`, what one share of our losses counts (1 - MoveWeights::aggression).
    ScoreLine(double us, double them, double our_discount, double their_discount, double our_loss_weight = 1.0)
        : x_(us, them), our_discount_(our_discount), their_discount_(their_discount), w_us_(our_loss_weight) {}
    void we_hit(double rate) {
        const double before = x_.them();
        x_.we_hit(rate);
        value_ += w_them_ * (before - x_.them());
    }
    void they_hit(double rate) {
        const double before = x_.us();
        x_.they_hit(rate);
        value_ -= w_us_ * (before - x_.us());
    }
    // D-066: a loss of `share` of us from another enemy unit (already scaled by its own strength).
    void others_hit(double share) {
        const double before = x_.us();
        x_.we_lose(share);
        value_ -= w_us_ * (before - x_.us());
    }
    // D-083 part 2 (M80): a loss of `share` of them from our partners' volleys (already scaled by their strength). It is
    // not this unit's value (the partners hit the focus whatever this move does): it weakens the focus's replies and
    // caps our later hits.
    void allies_hit(double share) { x_.they_lose(share); }
    // The next half-turn: later losses count less for the side that prefers them later.
    void next_half_turn() {
        w_us_ *= our_discount_;
        w_them_ *= their_discount_;
    }
    [[nodiscard]] double value() const noexcept { return value_; }
    [[nodiscard]] double us() const noexcept { return x_.us(); }
    [[nodiscard]] double them() const noexcept { return x_.them(); }

private:
    Exchange x_;
    double our_discount_;
    double their_discount_;
    double w_us_ = 1.0;
    double w_them_ = 1.0;
    double value_ = 0.0;
};

// D-066 (M56): what the enemy units other than the closest one can do to our unit in their next turn, from the
// end of our move, each scaled by its strength left after our shooting this turn.
struct OtherThreat {
    double unengaged = 0.0;        // shares of our unit: their shooting and charges while we stand unengaged
    double engaged = 0.0;          // while we are engaged: their charges (fights, if engaged with us); no shooting
    double survive = 1.0;          // P(our unit survives them), unengaged
    double survive_engaged = 1.0;  // the same while engaged
};

// D-066: our shooting this turn at an enemy unit other than the closest one (index into the context's others).
struct OtherShot {
    std::size_t index = 0;
    double share = 0.0;  // as a share of that unit
    double models_destroyed = 0.0;
};

// D-083 part 2 (M80): the group a unit moves with, from the army plan (MoveScoreContext::team()).
struct MoveTeam {
    struct Partner {
        core::UnitId unit;
        int arrival = kNoArrival;            // the plan's: our turns until it can attack the focus
        AttackMode mode = AttackMode::Shoot;
        float gap_mm = 0.0f;                 // to the focus now, edge to edge
        float catch_up_mm = 0.0f;            // its Move if it hasn't moved yet this phase (cohesion), else 0
        bool synced = false;                 // it reaches the focus by our next turn (arrival <= 1)
        double now = 0.0;                    // its expected volley on the focus this turn (shares of the focus)
        double next = 0.0;                   // and in our next turn
        std::vector<core::PosedModel> models;
    };
    core::UnitId focus;
    bool line = true;                        // the line follows the focus (else the closest enemy unit's, as before)
    std::vector<core::PosedModel> focus_models;
    AttackMode mode = AttackMode::Shoot;     // ours, in the plan
    std::vector<Partner> partners;           // unit order
    bool synced = false;                     // some partner reaches the focus by our next turn
    double support_now = 0.0;                // the synced partners' volleys this turn, summed
    double support_next = 0.0;               // and in our next turn
    float start_gap_mm = 0.0f;               // ours to the focus at the move's start
    float reach_mm = 0.0f;                   // approach: the line's horizon, our Move plus our attack's reach
    float per_turn_mm = 0.0f;                // approach: a turn's travel (M plus the D6's mean)
    // D-083 part 5 (M83): no group: the approach term alone (MoveWeights::approach_alone) towards the closest enemy
    // unit, which the line follows as before; no partners, no support.
    bool alone = false;
    // M87 (D-086): no group, and an area set in the plan: the approach heads for the area instead (centroid to its edge,
    // MoveWeights::objective_approach); the line stays the closest enemy unit's (`focus`), with no partners.
    std::optional<std::size_t> area;  // index into Mission::objectives
    core::Position area_centre;
    float area_radius_mm = 0.0f;
    double area_value = 0.0;  // one scoring of it for us, in shares (VP x vp_share)
    std::string area_text;    // "Centre (take)"
    // M156 (MoveWeights::purpose): no group, no area set and no lone approach: towards the closer of the closest enemy
    // unit (`alone`) and the nearest objective with VP we don't control (`area`), weighed by `purpose`.
    bool purpose = false;
};

// Everything the score needs about the position before the move: the two units, their threat ranges and rates,
// the turns left. Rates are cached by what changes them (range and half-range bands, [HEAVY], shooting type), so
// a candidate costs a few lookups and one exact outcome for our shooting.
class MoveScoreContext {
public:
    // `origin`: the state before the move (MoveUnits pending, or the move just started with no model moved). The
    // enemy is the enemy unit closest to `unit` there. `origin` must outlive the context. D-066: the other enemy
    // units are weighed too.
    // D-083 part 2 (M80): `plan`, the army plan of `unit`'s side in `origin` (army_plan(cache, origin, side): a caller
    // that has it passes it, so it is computed once per decision); nullptr: computed here. A unit with partners in it
    // follows its focus instead (see the file comment).
    // M91 (D-092): `sight`, the decision's TerrainSight (one per decision, shared with the army plan); nullptr: built
    // here under cover_on, as before. With plan_terrain on, an army plan computed here gets it too.
    MoveScoreContext(analysis::OddsCache& cache, const core::GameState& origin, core::UnitId unit,
                     MoveWeights weights = {}, const ArmyPlan* plan = nullptr,
                     std::shared_ptr<analysis::TerrainSight> sight = nullptr);
    // M91: the sight this context uses (nullptr without cover_on).
    [[nodiscard]] const std::shared_ptr<analysis::TerrainSight>& sight() const noexcept { return sight_; }

    [[nodiscard]] const core::GameState& origin() const noexcept { return origin_; }
    [[nodiscard]] const core::Unit& unit() const noexcept { return us_; }
    // D-074 part 3: every model of unit() has a round base (the round-only code paths, as before M66).
    [[nodiscard]] bool unit_round() const noexcept { return us_round_; }
    [[nodiscard]] const core::Unit* enemy() const noexcept { return enemy_ ? &*enemy_ : nullptr; }
    [[nodiscard]] analysis::OddsCache& cache() noexcept { return cache_; }
    [[nodiscard]] const MoveWeights& weights() const noexcept { return weights_; }
    [[nodiscard]] int turns() const noexcept { return turns_; }
    [[nodiscard]] bool start_engaged() const noexcept { return start_engaged_; }
    [[nodiscard]] const analysis::ThreatRanges& our_threat() const noexcept { return us_threat_; }
    [[nodiscard]] const analysis::ThreatRanges& enemy_threat() const noexcept { return them_threat_; }
    // The time preference: our and their per-half-turn loss discounts (1: no preference).
    [[nodiscard]] double our_discount() const noexcept { return our_discount_; }
    [[nodiscard]] double their_discount() const noexcept { return their_discount_; }
    // How much we win (positive) or lose (negative) the exchange, -1..1.
    [[nodiscard]] double lean() const noexcept { return lean_; }
    [[nodiscard]] ScoreLine new_line() const;

    // ---- the pieces score_move_plan is made of (shares of the target unit at full strength) ----
    // A whole unit's shooting across a unit gap (the enemy's reply, our next turn). M89 (D-090): `cover`, the target
    // has the benefit of cover (13.08).
    [[nodiscard]] double ranged_rate(bool ours, core::ShootingType type, bool heavy, float gap_mm, bool cover = false);
    [[nodiscard]] double melee_rate(bool ours);
    [[nodiscard]] double close_quarters_rate(bool ours);
    // Our shooting this turn from `positions`, each model at its own gap; `outcome` gets the exact outcome.
    [[nodiscard]] double our_shooting(const std::vector<core::Position>& positions, core::ShootingType type, bool heavy,
                                      analysis::AttackOutcome* outcome = nullptr, int* half_range_models = nullptr);
    // Edge to edge from each enemy model to the closest of our models at `positions`, closest first.
    [[nodiscard]] std::vector<float> enemy_gaps(const std::vector<core::Position>& positions) const;
    // How far the models at `positions` (ours or the enemy's) could still get away from `from` (a centroid) next
    // turn, as far as the battlefield allows (along the best of the fixed 16 directions, D-054).
    [[nodiscard]] float room_away(const std::vector<core::Position>& positions, bool ours,
                                  const core::Position& from) const;
    [[nodiscard]] core::Position enemy_centroid() const noexcept { return enemy_centroid_; }

    // The enemy's turn and our next turn from `line` (after our turn), the units `gap_mm` apart and unengaged,
    // our models' centroid at `our_centroid`. `reply` / `p_enemy_charge` get the enemy's reply. D-066: `others`, the
    // other enemy units' threat, if any.
    // D-083 part 2 (M80): `reply_elsewhere`, the focus replies to a partner, not to us (the shared reply).
    // M87 (D-086): `us_left`, what is left of our unit after the enemy's turn on the chosen reply (read only: no value
    // changes).
    [[nodiscard]] double hold_line(const ScoreLine& line, float gap_mm, const core::Position& our_centroid,
                                   std::string* reply = nullptr, double* p_enemy_charge = nullptr,
                                   double* p_survive = nullptr, const OtherThreat* others = nullptr,
                                   bool reply_elsewhere = false, double* us_left = nullptr);
    // The units engaged after our charge (or a combat we stay in): our fight now (`our_fighters`: the share of
    // our models that fight, we strike first), then their turn (they fight on or fall back) and ours.
    [[nodiscard]] double engaged_line(const ScoreLine& line, double our_fighters = 1.0, double* p_survive = nullptr,
                                      const OtherThreat* others = nullptr, double* us_left = nullptr);

    // ---- D-066 (M56): the enemy units other than enemy() ----
    [[nodiscard]] std::size_t other_count() const noexcept { return others_.size(); }
    [[nodiscard]] const core::Unit& other(std::size_t i) const { return others_[i].unit; }
    // Our shooting this turn from `positions` at other(i), each model at its own gap (0 if it is engaged, 04.02).
    [[nodiscard]] double our_shooting_at_other(std::size_t i, const std::vector<core::Position>& positions,
                                               core::ShootingType type, bool heavy,
                                               analysis::AttackOutcome* outcome = nullptr);
    // The best of our_shooting_at_other over the others, if it is worth more than `closest_share` (ours at enemy()).
    [[nodiscard]] std::optional<OtherShot> better_other_shot(const std::vector<core::Position>& positions,
                                                             core::ShootingType type, bool heavy, double closest_share);
    // Their threat to our unit standing at `positions` after our move; `shot`: the one we shoot this turn, if any.
    [[nodiscard]] OtherThreat other_threat(const std::vector<core::Position>& positions,
                                           const std::optional<OtherShot>& shot);
    // The survival weight (0 for a side that isn't losing the exchange).
    [[nodiscard]] double survival_weight() const noexcept { return survival_weight_; }
    // D-077 (M68): the scenario decides on points destroyed (D-076), and whether the side plays for D-007's draw (a
    // side losing the exchange without the tiebreak: D-066's closest-target rule for the other units' replies).
    [[nodiscard]] bool points_rule() const noexcept { return points_rule_; }
    [[nodiscard]] bool plays_for_draw() const noexcept { return !points_rule_ && lean_ < 0.0; }
    // D-083 part 2 (M80): the unit's group (nullptr: it has no partners).
    [[nodiscard]] const MoveTeam* team() const noexcept { return team_ ? &*team_ : nullptr; }
    // The terms of a unit with partners (0 without): approach and cohesion, and whether the focus's reply counts on
    // the unit at `positions` (its gap to the focus `gap_mm`).
    // `line_gap_mm`: the closest pair's gap to the line's enemy after the move, when the caller has it; a unit closing
    // in alone (its focus is that enemy) reads it instead of measuring again.
    [[nodiscard]] double approach_term(const std::vector<core::Position>& positions,
                                       std::optional<float> line_gap_mm = std::nullopt) const;
    // The synced partners support the line (it follows the focus and some partner reaches it by our next turn).
    [[nodiscard]] bool supported() const noexcept { return team_ && team_->line && team_->synced; }
    [[nodiscard]] double cohesion_term(const std::vector<core::Position>& positions) const;
    [[nodiscard]] double reply_share(float gap_mm) const;
    // M87 (D-086): the objective areas as this move sees them (nullopt: no mission, objective weight 0, or no scoring
    // ahead), and whether the candidates add spots on the areas (objectives_on).
    [[nodiscard]] const std::optional<ObjectiveOutlook>& objectives() const noexcept { return objectives_; }
    [[nodiscard]] bool area_spots() const noexcept { return area_spots_; }
    // D-182 (card_positions): the cards' VP for where the unit ends, and its rate in shares (null: off, or no card reads
    // where a unit stands).
    [[nodiscard]] CardPositions* card_positions() noexcept { return card_positions_ ? &*card_positions_ : nullptr; }
    [[nodiscard]] double card_rate() const noexcept { return card_rate_; }
    // M211 (D-241): the target markers whose missiles the unit's end is weighed against (none: as before).
    [[nodiscard]] const std::vector<WarheadThreat>& warheads() const noexcept { return warheads_; }
    // D-293 (mission_actions): the actions open to the unit where it ends, and their VP rate in shares (null: off).
    [[nodiscard]] bool action_bars_shooting() const noexcept { return action_bars_shooting_; }
    [[nodiscard]] ActionPositions* action_positions() noexcept { return action_positions_ ? &*action_positions_ : nullptr; }
    [[nodiscard]] double action_rate() const noexcept { return action_rate_; }
    // M89 (D-090): the terrain terms are on (cover_on), so the candidates add cover and hidden spots and detours.
    [[nodiscard]] bool cover_spots() const noexcept { return sight_ != nullptr; }
    // M91 (D-092, hold_fire): our unit ending at `positions` could hide in the enemy's turn if it held fire (13.09: it
    // takes cover and hides, and every model is within an area with a Dense feature). False with hold_fire off.
    [[nodiscard]] bool may_hold_fire(const std::vector<core::Position>& positions) const;
    // M89 (D-090): how our unit at `positions` stands against the enemy's reply in its next turn, for the rates below
    // until end_reply (score_move_plan sets it per plan; nothing happens without cover_on). `shoots`: the plan makes
    // ranged attacks this turn (then our unit is not hidden in the enemy's turn, 13.09). Returns the closest enemy
    // unit's view of us, for the reason.
    struct ReplyFacts {
        bool in_cover = false;
        bool hidden = false;
        bool unseen = false;
    };
    ReplyFacts begin_reply(const std::vector<core::Position>& positions, bool shoots);
    void end_reply() { reply_ = Reply{}; }

private:
    struct RateKey {
        bool ours;
        int type;
        bool heavy;
        std::uint64_t band;
        bool cover = false;  // M89 (D-090)
        friend auto operator<=>(const RateKey&, const RateKey&) = default;
    };
    [[nodiscard]] std::uint64_t band_of(bool ours, float gap_mm) const;
    [[nodiscard]] double our_next_turn(const ScoreLine& line, float gap_mm);
    [[nodiscard]] double enemy_turn_from(const ScoreLine& line, float from_mm, float to_mm, double* p_charge,
                                         double* p_survive, const OtherThreat* others = nullptr,
                                         double* us_left = nullptr);
    // P(the enemy's whole-unit shooting / melee / close-quarters shooting wipes out our unit as it is now).
    [[nodiscard]] double enemy_ranged_wipe(core::ShootingType type, bool heavy, float gap_mm, bool cover = false);
    // M89 (D-090): the enemy's reply on us (closest enemy) at `to_mm`, `stays` its models where they stand: the rate and
    // P(it wipes us out), blended for terrain while a reply is begun (else exactly the terrain-blind calls).
    [[nodiscard]] double reply_rate(core::ShootingType type, bool heavy, float to_mm, bool stays);
    [[nodiscard]] double reply_wipe(core::ShootingType type, bool heavy, float to_mm, bool stays);
    // Our whole unit's shooting at enemy() in our next turn, the enemy's area cover where it stands blended in.
    [[nodiscard]] double our_rate(core::ShootingType type, bool heavy, float gap_mm);
    [[nodiscard]] double blend(double plain, double terrain) const noexcept {
        return (1.0 - cover_w_) * plain + cover_w_ * terrain;
    }
    [[nodiscard]] double enemy_melee_wipe();
    [[nodiscard]] double enemy_engaged_wipe();

    // D-077 (M68): a hypothetical shot of ours (`ours`) at enemy() or of enemy() at us, [HAZARDOUS] priced.
    [[nodiscard]] analysis::ShotContext shot(bool ours, core::ShootingType type, bool heavy, float gap_mm) const;
    // D-077: enemy() engaged with another of our units still shoots us if it is a MONSTER/VEHICLE (10.06: its
    // MONSTER/VEHICLE models in close-quarters shooting, at -1): (share of us, P(it wipes us out)).
    [[nodiscard]] std::pair<double, double> enemy_elsewhere_shooting(float gap_mm);

    analysis::OddsCache& cache_;
    const core::GameState& origin_;
    MoveWeights weights_;
    bool points_rule_ = false;  // D-077: the points tiebreak (D-076)
    double rate_us_ = 0.0;      // D-077: hazard_rate of our unit against enemy(), and of enemy() against us
    double rate_them_ = 0.0;
    bool us_mv_ = false;        // D-077: our unit is a MONSTER/VEHICLE (17.03: it can be shot while engaged)
    bool enemy_mv_ = false;     // enemy() is a MONSTER/VEHICLE
    std::map<std::uint64_t, std::pair<double, double>> elsewhere_;  // band -> enemy_elsewhere_shooting
    core::Unit us_;
    std::optional<core::Unit> enemy_;
    std::vector<core::PosedModel> enemy_models_;  // D-074 part 3: with facings
    bool us_round_ = true;     // D-074 part 3: every model of ours is round (the round-only code, as before)
    bool enemy_round_ = true;  // every model of enemy() is round
    std::vector<core::BaseExtents> us_extents_;     // D-074 part 3: our models' half extents at their facings
    std::vector<core::BaseExtents> enemy_extents_;  // enemy()'s models' half extents at their facings
    core::Position enemy_centroid_;
    analysis::TargetSnapshot enemy_snap_;
    std::vector<float> our_ranges_;  // distinct usable ranged ranges (band_of)
    std::vector<float> enemy_ranges_;
    analysis::ThreatRanges us_threat_;
    analysis::ThreatRanges them_threat_;
    int turns_ = 0;
    bool start_engaged_ = false;
    bool enemy_engaged_elsewhere_ = false;  // with another of our units: it neither shoots us nor charges (04.02)
    double our_discount_ = 1.0;
    double survival_weight_ = 0.0;
    double lean_ = 0.0;
    std::map<RateKey, double> wipes_;
    std::optional<double> melee_wipe_;
    std::optional<double> engaged_wipe_;
    double their_discount_ = 1.0;
    std::map<RateKey, double> rates_;
    std::array<std::optional<double>, 2> melee_;
    std::array<std::optional<double>, 2> cq_;
    // (model index, shooting type, heavy, band, cover) -> that model's best volley alone
    std::map<std::tuple<std::size_t, int, bool, std::uint64_t, bool>, analysis::Volley> model_volleys_;

    // M89 (D-090): terrain, under cover_on only (sight_ null otherwise: nothing below is used).
    // An enemy unit's models as the sight tests see them (where they stand now).
    struct TerrainSide {
        std::vector<std::uint32_t> masks;  // each model's areas
        std::vector<char> hidden;          // 13.09 now
        std::vector<char> area_ok;         // it takes cover and is within an area (13.08's first condition)
        bool area_cover = false;           // every model area_ok: cover against every attacker
        std::vector<std::size_t> samples;  // the models sampled against our unit (its start centroid)
    };
    [[nodiscard]] TerrainSide terrain_side(const core::Unit& unit, const std::vector<core::PosedModel>& models);
    // Our model at `at` looking at a unit `side` describes: (some sampled model visible, the target has cover).
    [[nodiscard]] std::pair<bool, bool> our_view(const core::BasePose& at, const std::vector<core::PosedModel>& models,
                                                 const TerrainSide& side);
    // The enemy unit `models` / `side` looking at our unit as reply_ holds it, from where it stands: (visible, cover).
    [[nodiscard]] std::pair<bool, bool> stays_view(const std::vector<core::PosedModel>& models, const TerrainSide& side);
    // Visible and covered at an end the enemy moved to (gap `to_mm`).
    [[nodiscard]] bool moved_visible(float to_mm) const;
    struct Reply {
        bool active = false;
        bool area_cover = false;   // every model of ours takes cover within an area
        bool all_hidden = false;   // every sampled model of ours is hidden in the enemy's turn
        // M93 (D-094): and each has a Dense feature between it and the enemy's centroid: gone to ground (13.11.01), so
        // its detection range is 12", not 15".
        bool gone_to_ground = false;
        std::vector<core::BasePose> poses;  // our sampled models
        std::vector<std::uint32_t> masks;
        std::vector<char> hidden;
        bool stay_visible = true;  // the closest enemy unit, where it stands
        bool stay_cover = false;
    };
    std::shared_ptr<analysis::TerrainSight> sight_;
    double cover_w_ = 0.0;
    bool us_takes_cover_ = false;
    TerrainSide enemy_side_;
    Reply reply_;

    // D-066: an enemy unit other than enemy(), with its rates against us and ours against it.
    struct Other {
        core::Unit unit;
        std::vector<core::PosedModel> models;
        bool round = true;  // D-074 part 3: every model of it is round
        analysis::TargetSnapshot snap;
        analysis::ThreatRanges threat;
        std::vector<float> ranges;  // its distinct usable ranged ranges (bands of its shooting at us)
        bool locked = false;        // engaged with another of our units: it neither shoots us nor charges (04.02)
        float other_target_mm = 0.0f;  // its gap to the closest of our other units (its other targets), or far
        bool engaged = false;       // engaged at all: we can't shoot it (04.02; D-077: unless a MONSTER/VEHICLE, 17.03)
        bool mv = false;            // D-077: a MONSTER/VEHICLE unit
        double rate_us = 0.0;       // D-077: hazard_rate of our unit against it, and of it against us
        double rate_them = 0.0;
        double melee = 0.0;         // its melee on us, shares of our unit
        double cq = 0.0;            // its close-quarters shooting on us
        double melee_wipe = 0.0;    // P(its melee wipes us out)
        // (heavy, band, cover) -> (rate, wipe)
        std::map<std::tuple<bool, std::uint64_t, bool>, std::pair<double, double>> ranged;
        // D-077: band -> its shooting at us while we are an engaged MONSTER/VEHICLE (17.03, at -1): (rate, wipe)
        std::map<std::uint64_t, std::pair<double, double>> at_engaged_us;
        // (model index, shooting type, heavy, our band, cover) -> that model's best volley at it
        std::map<std::tuple<std::size_t, int, bool, std::uint64_t, bool>, analysis::Volley> our_volleys;
        // (shooting type, heavy, every model's band, M89: every model's sight, empty terrain-blind) -> (share, models
        // destroyed)
        std::map<std::tuple<int, bool, std::vector<std::uint64_t>, std::vector<std::uint8_t>>, std::pair<double, double>>
            our_shots;
        TerrainSide terrain;  // M89 (D-090), under cover_on
    };
    [[nodiscard]] std::uint64_t other_band(const Other& o, float gap_mm) const;
    [[nodiscard]] std::pair<double, double> other_ranged(Other& o, bool heavy, float gap_mm, bool cover = false);
    // D-077: its shooting at us while we are an engaged MONSTER/VEHICLE (17.03, at -1), cached by band.
    [[nodiscard]] std::pair<double, double> other_at_engaged_us(Other& o, float gap_mm);
    [[nodiscard]] float gap_to_other(const Other& o, const std::vector<core::Position>& positions) const;
    std::vector<Other> others_;
    // D-083 part 2 (M80)
    void make_team(const ArmyPlan& plan, const core::Unit& focus, bool line);
    void make_lone_approach(const core::Unit& closest);
    void make_purpose_approach();  // M156
    std::optional<MoveTeam> team_;
    // M87 (D-086)
    void make_area_approach(const ArmyPlan& plan, const AreaSet& set);
    std::optional<ObjectiveOutlook> objectives_;
    bool area_spots_ = false;
    std::optional<CardPositions> card_positions_;  // D-182
    std::optional<ActionPositions> action_positions_;  // D-293
    bool action_bars_shooting_ = true;
    double action_rate_ = 0.0;
    double card_rate_ = 0.0;
    std::vector<WarheadThreat> warheads_;  // M211 (D-241)
};

// The whole-turn score of ending the move at `plan` (cheap: every candidate gets one).
[[nodiscard]] MoveScore score_move_plan(MoveScoreContext& ctx, const PlannedEnd& plan);

// The same from the engine's own answers in `after` (the state after the simulated move was committed, D-054):
// the shooting from best_shooting, and, when `with_charge_prospect` and a charge is possible, charge_prospect's
// exact odds per roll and the models each roll engages (with our shooting's expected kills taken off the enemy's
// front). D-066: best_shooting at every enemy unit, the best one shot (the kills come off that unit's front).
[[nodiscard]] MoveScore refine_move_score(MoveScoreContext& ctx, const PlannedEnd& plan, const core::GameState& after,
                                          std::uint64_t seed, bool with_charge_prospect);

}  // namespace wh40k::ai::normal
