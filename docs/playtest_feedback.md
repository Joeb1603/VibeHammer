# Playtest feedback: the user's notes from playing `main`

Notes from the user's playtest of `main` after batch 4.1 (M145-M155), recorded 2026-12-12 against `fa1b734`. Nothing
here had been done then; items 1 and 2 are done since (D-158), items 4 and 5 too (D-159), item 7 (D-160), item 3's cards (D-161) and item 6 (M156, D-162). Each item says what was seen, what the code does today (where it was checked) and what a fix
could look like. A fix needs a milestone in `PLAN.md` first, agreed with the user. `docs/botfeedback.md` holds the
older bot notes (M70); item 6 below overlaps its first item.

The items fall into three groups:
- the client: items 1-5 and 7 (roadmap Phase 6);
- the bot: item 6 (roadmap Phase 5);
- the words of the mission cards: item 3 (Phase 6, with the cards' data from Phase 2).

## 1. Seeing the opponent's dice (the user's top item)

- [x] **Done (D-158).** "Wait for me on the bot's dice", on by default; volleys are still one card per roll.
- **Seen.** With the bot as opponent you can't tell what it rolled: its dice go by without you seeing them. The
  user wants an option that makes you accept each of the enemy's rolls before the game goes on, **on by default**.
- **Today.** `AppSettings::show_dice` (D-033) is already on by default, but a bot's dice card rolls and continues by
  itself at the bot's speed (`dice_popup.hpp`, D-054, D-062): it shows no Continue button. So "on" shows the bot's
  rolls only for as long as the bot's pace allows. If `vibehammer_settings.json` turned `show_dice` off in an earlier
  game, every pop-up is off, the human's own too.
- **A fix.** A new setting, "Wait for me on the opponent's rolls", on by default: a bot's dice card stops with a
  Continue button, like the human's own. Possibly by roll kind (hit, wound, save, damage, battle-shock, charge), so
  that a 20-shot volley is one card and not one click per die. Check that the defaults and the saved settings file
  don't leave it off for someone upgrading.

## 2. The secondary-card draw is shown as a dice roll

- [x] **Done (D-158).** A Draw button, no dice, then the card drawn face up with its words.
- **Seen.** Drawing secondary cards (Tactical) feels odd: it's a dice roll.
- **Today.** M127 (D-129) made each draw a `RollDice{SecondaryDraw}`: D6s that pick a card uniformly from the deck, so
  that drawing goes through D-095's dice like every random event (determinism, saves and replays). The client words it
  "Draw a secondary mission" and shows the dice card (`dice_cards.cpp`).
- **A fix.** Keep the engine as it is (the dice keep the game replayable), but show the draw as a draw: a "Draw"
  button and the card turned face up, with no dice faces shown. The D6s can stay in the log for anyone who wants them.

## 3. The mission texts and other descriptions are hard to follow

- [x] **Cards done (D-161).** Each card starts with its aim, and its rows read as sentences. Other descriptions wait
  for the user's worst examples.
- **Seen.** The mission texts are "about as clear as mud", and other descriptions, missions' especially, are weak.
  (The user raised this twice.)
- **Today.** No card's own text is stored: the client writes each card in our own words from its structure
  (`card_text.hpp`, M133, D-135), which reads like the scoring language (rows, counts, filters) rather than a card.
- **A fix.** A writing pass on `card_text` with the user: for each card a one-line summary first ("Hold more
  objectives than your opponent"), then what scores, when and how much, then the details. Check each card's words
  against the app's card in `docs/gdmissions/` for clarity (in our own words, not its text). The same pass for the
  other weak descriptions the user meets: secondaries' WHEN DRAWN, actions, card rules' selections, the Mission
  panel's VP lines. Ask the user for the worst examples first.

## 4. Fire Overwatch's targets are picked only from the top bar

- [x] **Done (D-159).** Snap shooting is picked on the board, the shooter fixed.
- **Seen.** In Fire Overwatch the targets were picked only through the top bar, not by clicking on the board as
  in a normal Shoot.
- **Today.** Not yet checked in the code. Fire Overwatch's unit answers a `SnapShoot` decision with a Shoot of type
  Snap (D-097, M96), and the decision panel has its own path for it (`decision_panel.cpp`).
- **A fix.** Snap shooting uses the same board flow as the Shooting phase: click shooters and targets on the board,
  with the same previews. Confirm by a save waiting at a SnapShoot decision (`--load`) before planning it.

## 5. Who is shooting whom isn't shown

- [x] **Done (D-159).** A line per attacking model, coloured by weapon, and a banner; kept while the dice show.
- **Seen.** There is no visual cue for what is shooting what, the bot's shooting especially.
- **A fix.** While a unit's attacks are declared and resolved, draw a line or arrow from each firing model (or the
  unit) to its target unit, coloured by weapon, and keep it during the dice. The same for fights (who fights whom),
  overwatch and the opponent's turn. A short "Hive Tyrant shoots Legionaries 1 with Heavy venom cannon" banner too.

## 6. The bots don't go for objectives or kills; they play to survive

- [x] **Done in M156 (D-162).** Idle unit-turns measured in the arena; units with nowhere to go now head for the
  enemy or an objective (`purpose`) and the bot counts its own losses less (`aggression`, the Aggressive preset), both on
  by default: about half as many idle units, far fewer games without a fight, and not worse in the arena.
- **Seen.** Some bot units mess about off the objectives and don't try to take them or kill anything: they seem
  to be trying only to stay alive.
- **Today.** This is `docs/botfeedback.md`'s item 1 again (2026-11-09, M70), after M78-M83 (teamwork), M87 and M134
  (objectives and the mission forecast). Each unit's move is still scored largely on its own exchange with the
  enemy (D-066, D-077), so a unit that loses its trade holds back. The objective terms (D-086) are written for the
  house mission and only read the mission pack's forecast; M91's terrain and objective play is off by default
  (D-092).
- **A fix.** Roadmap Phase 5 item 1 (mission-generic scoring: value moves by the expected VP swing) and the army-wide
  position (arriving together). Bot personalities (`PLAN.md`'s Later item 2) could give an Aggressive preset now.
  Measure "turns a unit spends more than 12\" from any objective and any enemy" in the arena, so the fix can be shown.

## 7. Help picking the right weapon for the target

- [x] **Done (D-160).** Each weapon choice shows its expected outcome at the target; the best is green.
- **Seen.** When selecting targets, the user wants to see which attack is more effective: a strong attack (high
  S, AP, D) against a tough target, many dice against a horde.
- **Today.** The client's attack previews (`selection_attack_values`, M153) show the values a profile is built
  from, not an outcome. The bot already computes expected damage per weapon and target (its odds cache).
- **A fix.** On the target picker, an expected-outcome line per weapon and candidate target: average wounds caused
  and models killed (or "best into this target" / "wasted on this target" badges), from a read-only core query of
  the expected hits, wounds, failed saves and damage. The core part is a query like the bot's odds (shared, not the
  bot's code). Rank the targets in the list by it.

# Second playtest (2026-12-20)

The user's play of `main` after M172 (a custom battle, Tyranids against the Chaos Space Marines bot, the mission pack,
army rules on). Their theme: "clarity clarity clarity", and only tell the player what is relevant. Items 1-15 and 17-21
are the clarity batch (D-181); item 16 is the bot's and has its own thread.

1. [x] Show the roll-off result clearly, with the winner (D-181 section 1).
2. [x] Place units in ranks at deployment, not one long line (section 2).
3. [x] Show whether Fire Overwatch is worth taking (section 3).
4. [x] Move the roll box beside the board, and let it be dragged (section 4).
5. [x] Say why the player is suddenly rolling, and a notice at the start of each of the bot's phases (section 5).
6. [x] Skip empty wound and save steps (section 6).
7. [x] Each side's OC on every objective of the mission pack, in place of "0/0" (section 7).
8. [x] Only offer stratagems the unit can use (section 8).
9. [x] An end-of-round summary (section 9).
10. [x] Hover any rule, ability, keyword, stratagem or card for a one-line summary; fix truncated button text
    (section 10).
11. [x] An arrow from the attacker to its target, both highlighted while the dice roll (section 11).
12. [x] Both lines in the roll box, the deciding stats highlighted, the working in words (section 12).
13. [x] Re-rolls: the rule's text, the dice before and after, no die indices (section 13).
14. [x] Grey out Commit while the move isn't legal (section 14).
15. [x] Why a unit can't shoot or be targeted, on hover (section 15; the Plunder part was a misunderstanding).
16. [x] The bot: objectives, the beacon card and idle units, each change beating the current bot first (M156b,
    D-182: card selections and the cards that score where a unit stands kept on; the VP an area denies and shooting
    units' charges measured no gain and left off; which unit holds an area is open). Since M156c (D-186) the
    VP an area denies and shooting units' charges are on too, by the user's standard of 2026-12-22.
17. [x] Attack batch buttons named after their weapons (section 17).
18. [x] Random attack rolls in plain words (section 18).
19. [x] Make turning models easier to find (section 19).
20. [x] Mark the battlefield's centre, and its circles when a card counts them (section 20).
21. [x] Pass or fail in big text, waiting for OK (section 21).

# Third playtest (2026-12-22)

The user's play of `main` at 8fa7946 (a custom battle on the mission pack at Incursion, army rules on): the Chaos Space
Marines bot (Side A, Defender, Vital Link, 960 points) against the user's Tyranids (Side B, Destroyer's Wrath, 1,030
points). The Tyranids won 62-29. The bot destroyed four Tyranid units and lost one, but lost on objectives: Destroyer's
Wrath gave the user 4 + 6 VP in every round from 2 to 5, 40 of their 62. The replay is
`/mnt/project-files/replays/exported_replay_gg.json` (format 8, 1,121 steps; step numbers below index its `"steps"`).

**The bot** (read from the replay, the bot's reasons printed at each of its decisions):

1. [x] The south was left to the user. Legionaries 4 advanced onto South centre in battle round 1 (step 38) but were
   caught by the Genestealers and went back to the Defender's home; from the user's round 1 turn the Tyranids held South
   centre and South expansion to the end, and with them Destroyer's Wrath's "more objectives than you" row (6 VP a
   round). Every other unit went north or to the centre.
2. [x] Units left the home objective to join an attack. In round 4 the Legionaries 4 (step 803) and the Havocs (step
   815) advanced off the Defender's home "on Hive Tyrant 5" with the rest of their group; the home was lost at step 823
   and never held again, and the Legionaries reached North expansion only in round 5, after the bot's own Command phase
   scoring, so Vital Link scored nothing that round. With D-182's `hold_denial` and `shooter_charge` on (D-186) the bot
   still makes both moves: a unit in an attack group is not offered to the area sets.
3. [ ] The Chaos Terminators (370 points, the bot's best unit) stayed locked with the Tyrannofex from the user's round 3
   charge to the end, wounding on 6s, and chose Remain Stationary in rounds 4 and 5 (steps 802 and 1005) rather than
   falling back towards an objective. A judgement call, worth a look.
4. [ ] First turn shooting split weakly: the Terminators fired four combi-bolters at the Hive Tyrant and four at a
   Screamer-killer (step 94, 0.07 models expected). Minor.
5. Done well: the round 3 charge into the Genestealers (declared at step 590, the move at step 592) ended 2.4" from the Hive Tyrant, so the Tyrant
   couldn't fight.

**The user's requests for the bot:**

6. [x] Plan ahead to spoil the opponent's mission (for example, go into their territory when their card scores for
   keeping it empty), without throwing units away for it. Today the bot reads the opponent's cards only at the scorings
   after this turn and the next, so an end-of-battle row counts only in the last turn or so.
7. [x] Notice a set building up, such as the opponent holding every central objective. Today each objective is valued
   with the others as they stand (`objective_values`), so the last missing objective of a set is valued but a set two
   or more short is worth nothing.
8. [x] Judge the bot by whether it visibly plays better and is better to play against, not only by wins (D-186).

Items 1, 2, 6 and 7 are M156d (D-188: a set's build-up, the end of the battle's scorings, holders kept out of the attack
groups; replayed, the bot now holds the home and spreads out to take objectives; D-188 section 5). Whether to keep this replay in the repo: as a bot check
it is worth keeping once that pull request adds a test that reads one of its decisions (the round 4 move off the home,
step 803); as a plain replay regression it adds nothing the existing mission-pack replays don't (583 KB).

**The client** (one line each, with where it is handled):

9. [ ] The attack line is missing on the hit roll: "Fix UI, UX and playability issues".
10. [ ] 6s are highlighted when they do nothing: "Fix UI, UX and playability issues".
11. [ ] A re-roll animates every die, not only the re-rolled ones: "Fix UI, UX and playability issues".
12. [ ] A unit with nobody to fight looks ready to fight: "Fix UI, UX and playability issues".
13. [ ] Objective names drawn over the wrong area: "Build the sleeker game UI".
14. [ ] The charge target picker is confusing: "Build the sleeker game UI".
15. [ ] Highlight the unit the enemy selects: "Build the sleeker game UI".
16. [ ] Both datasheets in the dice panel: "Build the sleeker game UI".
17. [ ] The Strength against Toughness table: "Build the sleeker game UI".
18. [ ] An "in combat" marker: "Build the sleeker game UI".
19. [ ] The unit comparison: "Build the sleeker game UI".
20. [ ] A Fast mode: on the roadmap.
