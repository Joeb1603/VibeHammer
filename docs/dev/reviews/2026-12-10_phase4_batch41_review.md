# Batch 4.1 review: what was delivered, what was checked, the sentence-form reader, and a proposed batch 4.2 (2026-12-10)

M155 (D-157) ends batch 4.1 (M145–M155) of the roadmap's Phase 4, army rules as data (`PLAN.md`, "Phase 4 of the
roadmap: the batch (M145 onwards)"). It changes no code. It regenerates the coverage table, runs the arena and the soak
with army rules on for every faction, measures the sentence-form reader the user asked for, gathers the batch's open
items in one place, and **proposes** a batch 4.2 for the rest of Chaos Space Marines and Tyranids. Batch 4.2 is planned
with the user once they answer section 8's questions; nothing here is planned on Claude's own.

## 1. What batch 4.1 delivered, milestone by milestone

| Milestone | Decision | Delivered |
|---|---|---|
| M145 | D-147 | The effect layer's design (the survey of the stock lists' 43 rules, the blocks, the record format), one modifier pipeline for every characteristic and roll (app 02.02.01's order and limits, 02.02.02, D-011's caps; `core/rules/modifier_pipeline.hpp`), the weapon abilities query, the rules inventory with a source key and text hash per rule, the coverage report `docs/dev/coverage/army_rules.{md,json}`, the pre-game notice and the datasheet window's labels. Play byte for byte. |
| M146 | D-148 | The record kernel: records in `data/rules/<catalogue>/` read strictly, `Shared<ArmyRulesState>`, attachment at build (22.02 per part, 22.04, 19.04, enhancements, detachment rules), the passive blocks (`modify`, `grant`, `critical`, `cover`, `ignore_modifiers`, `roll_change`), auras (22.01). 22.05 Plunging Fire's TOWERING clause with 23.03 as a core source. 7 of the 43 applied. |
| M147 | D-149 | Re-rolls and roll changes (`reroll`: ones, any, one; `roll_change`'s `set`), optional uses and once-per limits (`GameState::rule_uses`), the roller's own `RollDice{Reroll}` for a mandatory re-roll, `UseRule` in the AfterRoll window. 11 of 43. |
| M148 | D-150 | Triggered effects: twelve triggers in app 01.03.02's order, steps (tests, mortal wounds with 22.03, selections and choices, a D6, CP), persisting effects and selections with one lifetime mechanism (`GameState::rule_effects`). 22 of 43. |
| M149 | D-151 | Faction stratagems as data (the `Stratagem` id, CP, WHEN, TARGET, 15.01's limits, app 15.01.01's cost changes), healing and returning models (app 02.02.04, 01.02.03), Fleshy Curse's table. 33 of 43. |
| M150 | D-152 | Moves out of sequence (`ends_move`, a rule's Normal move through the movement sub-machine, app 09.05.01 and 07.02.01), Overrun's consolidation, eligibility after Advancing or Falling Back, a Charge roll modifier at a target, Fights First granted, redeploying after deployment. 39 of 43. |
| M151 | D-153 | The long tail: hand-written blocks behind the record interface (Hive Predators, Black Crusade), grants against some targets, `choose`'s named options and `"unlike"`, app 05.03.02's attack pools, app 05.04.05's fight on death, a wounds-remaining condition. **Every rule of the four stock lists applied** (44 records; the Tyrannofex's Damaged is the 44th). First replay with army rules on (`tests/replays/m151_army_rules.json`). |
| M152 | D-154 | Phase 3's muster leftovers: the allies rules typed from Wahapedia (Titanic Support, Freeblades, Dreadblades, Titanicus Traitoris's swap), BSData's 101 unknown category limits read as conditional caps (none unknown now), the 116 bearer-less enhancements corrected from Wahapedia and BSData's other bearers cross-checked (69 differences listed, none applied). |
| M153 | D-155 | The client for army rules: a cards window beside a human's decision, rule names in headlines, each record modifier and re-roll with its source on the dice cards and previews, the datasheet window's rules in effect, aura rings, the sidebar's Stratagems panel. Army rules off shows exactly as before. |
| M154 | D-156 | The bot for army rules: its odds, threat ranges and snapshots read the records; one chooser simulates every optional use, faction stratagem, cost change and rule choice to the end of the phase. Keys by D-092's rule: `army_rule_odds` +36, `rule_uses` +30, `faction_stratagems` +32 (on); `stratagem_discounts`, `rule_choices` +0 (off). The army-rules identity set recorded (1,275 games). |
| M155 | D-157 | This review. No code change. |

Batch 4.1's "Done when", item by item:
- **Every rule of the four stock lists applied and tested:** yes (M151, `D153_StockLists`; 44 records, three of them with a
  hand-written block, each with `AR_<Rule>_*` tests).
- **With army rules on, a bot-against-bot game with each of the three detachments runs to the end, and the soak stays
  legal for every faction:** section 2 (the Strike Force stock lists carry all three detachments: Veterans of the Long
  War and Cabal of Chaos against Invasion Fleet).
- **The coverage table is generated:** yes (section 3).
- **Titanic Support, the allies' conditions, the unknown limits and the 116 bearers are read:** yes (M152).
- **The review has planned batch 4.2:** this review proposes it; the user's answers to section 8 plan it.

## 2. What was checked

From the milestones' reports, as the orchestrator checked them after each one:
- **Tests at the end of M154:** core 2,068 of 2,068, client 611 of 611, bot 446 of 446 (23 disabled: regenerators and
  screenshot writers), the guards (every replay and save byte for byte, the coverage checks) 134 of 134.
- **Army rules off, play byte for byte:** every milestone kept every older replay and save byte for byte; M154's
  40-game identity check against the reference binary (`main` before the batch): 14 runs, 535 games, identical in every
  field.
- **Army rules on:** M154's army-rules identity set, 1,275 games (the stock lists at Incursion both ways, the four
  random-armies runs, the matrix), all finished, 0 rejected, 0 reverted, 0 fallbacks; decision times at Strike Force p95
  153–158 ms, the slowest 4.0 s (the move planner's).
- **The final identity set (army rules off, the orchestrator's):** the batch's final Release binary (c752576, built
  clean with no extra flags once 0ee95e3 and 4b751ba had fixed two GCC `-O3 -Wmaybe-uninitialized` false positives in
  `rule_record.cpp` and `record_effects.cpp`) against `main`'s dc0e523 binary, `--per-game 1`, 13 runs of 200 games and
  the matrix's 75: all 2,675 `game` lines identical, every game clean and finished. The early 40-game check after M153
  (4b751ba) was identical too.
- **Finding: M154's army-rules identity set doesn't play army rules on the matrix.** Its matrix entry (`--matrix 1
  --army-rules 1`) strips each stock list's roster (`arena_main.cpp`: `lists[side]->roster.reset()`, M139's choice so
  that every pairing of force dispositions can be played), so the inventory has no army faction and no detachments, and
  no army rule (22.02) or detachment rule attaches. Against the run with army rules off, all 75 matrix games have the
  same actions and trace (only the state hash differs: the inventory is carried). A one-game `--trace 1` shows no rule
  used on the matrix, while the stock lists on the house mission with `--army-rules 1` use Dark Pacts through the
  chooser. The stock lists at Incursion keep their rosters; the random-armies entries (format-1 lists, without a roster
  either) were not checked here. Mission-pack games with army rules are played only by the soak's random rosters.
  Question 11.

M155's own checks (Release `wh40k_bot_arena` at c752576, built before this review; the coverage table regenerated with
the Debug `wh40k_datasheet_check`):
- **The coverage table regenerated** (`python3 tools/fetch_bsdata.py --all --checker
  build/linux/src/tools/wh40k_datasheet_check`): nothing changed, in `data/` or in the reports (1,086 datasheets
  converted, 972 load, 516 with list building; 10,476 rules, 731 by the engine, 51 by records, 9,691 not applied), as
  expected: no milestone since M151 changed a record or the fetch tool's output.
- **The reports still agree:** `ctest -R 'D147_|D137_|D139_|D105_FetchTool'`: 32 of 32 passed.
- **The soak, army rules off** (`--soak 1 --games 3`, Strike Force, the batch's final soak): "108 faction rows, 108
  drawn, 108 clean ..., 0 not drawn for Phase 4, 0 not drawn at this battle size; 0 rosters with legality unverified
  (D-146); house mission 108 of 108 games clean, mission pack 108 of 108; 4 datasheet rows left out for Phase 4" (the
  Cybernetica Datasmith, Lemartes and the Primaris Psyker in two catalogues: an unreadable Feel No Pain). All 36
  factions drawn and clean in each of the three rounds; 0 rejected, 0 reverted, 0 fallbacks in every game; exit 0.
- **The soak, army rules on** (`--soak 1 --games 3 --army-rules 1`: every faction's random Strike Force roster with its
  rules inventory and the records that apply): the same summary, word for word: 108 of 108 rows drawn and clean, house
  108 of 108 and pack 108 of 108 games clean, 0 unverified, the same 4 rows left out; 0 rejected, 0 reverted, 0
  fallbacks in every game; exit 0. Against the run with army rules off, 8 of the 216 games differ, all on the house
  mission and all with Chaos Space Marines or Tyranids on a side (the only factions with records): 8 of those 12 house
  games. Their 12 pack games are the same as with army rules off (round, steps
  and winner). **Found and fixed at the batch's end (the orchestrator's):** two random-roster games on the pack
  (`--random-armies 1 --faction-a chaos_space_marines --faction-b tyranids --mission-pack roster --games 2 --per-game 1`)
  had the same actions and trace hashes with army rules on and off. A probe of the built state showed the records
  carried but **no attachment at all**: `build_game_state_impl`'s mission-pack branch (M126) built the expanded scenario
  without passing on M146's list of built parts, so in every mission-pack game with army rules on no army rule (22.02)
  or datasheet or wargear ability (22.04) attached to a unit; enhancements, detachment rules and faction stratagems
  (attached without a part) still played, which is why the stock lists on the pack played differently while random
  rosters (whose detachments and enhancements have no records) did not. The client's mission-pack battles had the same gap with the
  builder's "Army rules" box ticked (its default). The fix passes the parts on (`scenario_loader.cpp`, one argument;
  read only with army rules on, so the off path is untouched), with the test
  `R22_02_FactionAbilities.AnArmyRuleAttachesInAMissionPackGame` (the stock Strike Force lists on a Take and Hold
  layout: Dark Pacts and Synapse on every unit that has them; it fails without the fix). The same one-game trace now
  uses Dark Pacts, Resilient Organism and Shadow in the Warp through the chooser. The soak with army rules on, run
  again on the fixed binary (751755d, `--soak 1 --games 3 --army-rules 1`): the same summary, 108 of 108 rows drawn and
  clean, house 108 of 108 and pack 108 of 108 games clean, 0 rejected, 0 reverted, 0 fallbacks, exit 0. With army rules
  off the fix changes nothing (the parts are read only with army rules on): the first 15 matrix games of the identity
  set are identical to `main`'s binary, and the full `ctest` passed (3,194 of 3,194). The matrix half of question 11
  stands.
- **The stock lists at Strike Force with army rules on, both ways** (`--army-a
  data/armies/chaos_space_marines_strike_force.json --army-b data/armies/tyranids_strike_force.json --battle-size
  strike_force --army-rules 1 --games 3 --per-game 1`, the house mission): `--first A`: 3 of 3 finished, winners B, A, A
  (round 5 each, 1,786-1,877 steps), 0 rejected, 0 reverted, 0 fallbacks; decisions p95 141 ms, slowest 4.1 s.
  `--first B`: 3 of 3 finished, winners B, A, A (round 5 each, 1,852-2,047 steps), 0 rejected, 0 reverted, 0
  fallbacks; decisions p95 194 ms, slowest 5.1 s (the move planner's, as before the batch). The Strike Force lists carry
  all three detachments (Veterans of the Long War and Cabal of Chaos against Invasion Fleet), so each runs to the end
  with army rules on. One game on the pack with the same lists (`--mission-pack take_and_hold,take_and_hold`) finished
  clean too.

## 3. The coverage numbers

`docs/dev/coverage/army_rules.md` counts every rule each of the 36 faction catalogues offers beyond the core rules. A
shared rule counts once in every catalogue that offers it (Dark Pacts in Chaos Space Marines and in the catalogues that
take its units as allies), so the totals count catalogue entries, not distinct rules.

| | Rules | By the engine | By records | Hand-written | Not applied |
|---|---:|---:|---:|---:|---:|
| Before the batch (M145, dc0e523) | 10,476 | 727 | 0 | 0 | 9,749 |
| After the batch (M151 onwards; unchanged by M152–M155) | 10,476 | 731 | 51 | 3 | 9,691 |

The four more "by the engine" are one BSData detachment entry, a bare "Sustained Hits", linked from four catalogues
(Genestealer Cults, Imperial Knights, T'au Empire, Tyranids): M151 counts a core weapon ability's name with an X of 1 as
the engine's (D-153 decision 6). The 51 + 3 entries are the 44 records (three of them with a hand-written block: Black
Crusade, Hyper Adaptations, Predatory Imperative) and the shared rules counted in more than one catalogue.

The two factions of the batch, applied / rules (catalogue entries):

| Catalogue | Army rules | Datasheet abilities | Wargear abilities | Detachment rules | Enhancements | Stratagems | Core abilities |
|---|---|---|---|---|---|---|---|
| Chaos Space Marines, before | 0 / 19 | 0 / 256 | 0 / 2 | 0 / 19 | 0 / 62 | 0 / 93 | 21 / 21 |
| Chaos Space Marines, after | 2 / 19 | 4 / 256 | 0 / 2 | 2 / 19 | 6 / 62 | 9 / 93 | 21 / 21 |
| Tyranids, before | 0 / 11 | 0 / 76 | 0 / 1 | 2 / 17 | 0 / 34 | 0 / 51 | 11 / 11 |
| Tyranids, after | 3 / 11 | 7 / 76 | 0 / 1 | 4 / 17 | 4 / 34 | 6 / 51 | 11 / 11 |

What is left of each faction's own rules is in section 7.1 (the catalogue entries above also hold the allied units'
rules: Chaos Daemons, Chaos Knights, Titans and Unaligned Forces in the Chaos Space Marines catalogue).

## 4. The long tail: what needed hand-written or late blocks, and what that predicts

Of the stock lists' 44 rules:
- **Hand-written: 2 blocks in 3 records** (7%). Black Crusade (a count of the wounds one ability inflicted this turn)
  and Hive Predators ([PRECISION] on part of an attack pool: app 05.03.02), the latter used by Hyper Adaptations and
  Predatory Imperative. D-147's survey had named both.
- **Moved to a later milestone, 6:** healing and returning models (M148 to M149), Hyper Adaptations and Predatory
  Imperative (M148/M149 to M151), Black Crusade (M150 to M151), Death Frenzy (needed app 05.04.05's fight on death), and
  the Tyrannofex's Damaged (found in M145 to be a datasheet ability, not app 24.39). Each needed engine work no block
  had: the move was the engine, never the record.
- **Blocks added after D-147's design:** grants against some targets (`grant`'s `"attacks"`), `choose`'s named options
  and `"unlike"`, a wounds-remaining condition, TARGET's `unengaged` / `near_trigger_unit` / `engaged_with` /
  `about_to_consolidate`, the triggers `ends_move`, `deployed`, `consolidate_step`, `targets_selected`,
  `stratagem_targets`. D-147 section 2's closed lists held; each addition was a new case of a listed block.

**What it predicts.** The stock rules were chosen because they were there, not because they were easy; they needed every
kind of block. The remaining 399 rules of the two factions (section 7.1) reuse those blocks but need new *cases*: the
sentence-form reader (section 5) finds a missing block in about two of every five rules it reads to the end, and a hand sample of the rules it reads in part (20 rules) found 16 needing a new block or condition, 3 long tail and 1
only a reading gap. The long tail looks like 5-10% of the rules (new units added to the army, charges out of phase,
"moved over during that move", a rule changing another rule's test), close to batch 4.1's 7%. **The work of batch 4.2
is mostly new block cases in the engine, not records:** the conditions, triggers and permissions of section 7.2.

## 5. The sentence-form reader: measured, and the verdict

The user's answer (2026-12-08): "Records are written by hand for now. The review measures how many rules a sentence-form
reader would draft. It proposes a drafting tool only if that pays off."

**How it was measured** (`tools/measure_sentence_forms.py`, the review's measurement; no test runs it; D-157 has the
method's decisions):
- **The corpus.** Every rule of the coverage report with its source text, found by the report's FNV-1a 64 hash among
  BSData's texts (`data/units/`, `data/catalogues/`) and Wahapedia's stratagems: 10,476 entries, every one found but 43
  whose text is empty. A text shared by catalogues is read once: 3,799 distinct texts, 591 of them in the two
  factions' catalogues.
- **The reader.** 136 sentence forms (regular expressions over the normalised text: lower case, markdown and HTML
  stripped), each tagged with the D-147 block it drafts (WHL, AUR, TRG, DUR, LIM, DEC, STR, MOD, GRT, CRT, CVR, IGN,
  RRL, RCH, TST, MW, CP, HEAL, MOV, FOD, SEL; a D6 step) and whether that block exists after M151 or not yet ("needs:
  ..."). The forms were written from the 44 stock rules' texts (the training set), then given one general pass over the
  two factions' grammar (unit phrases, TARGET lists, punctuation), then frozen and run over everything.
- **A sentence is read** when, once every form's match is cut out, no content word is left. A rule is **drafted whole**
  when every sentence is read and every form's block exists; **read, a block missing** when every sentence is read but a
  block is missing; **in part** when some sentence isn't read; **not at all** when no form matched.

**Results.**

| Set | Distinct texts | Drafted whole | Read, a block missing | In part (half or more read) | Not at all |
|---|---:|---:|---:|---:|---:|
| The 44 stock rules (training set) | 44 | 42 | 1 (Hyper Adaptations) | 1 (Black Crusade) | 0 |
| Chaos Space Marines' and Tyranids' own rules not applied | 399 | 63 (16%) | 39 (10%) | 269 (50) (67%) | 28 (7%) |
| — Chaos Space Marines | 244 | 37 | 26 | 169 (26) | 12 |
| — Tyranids | 155 | 26 | 13 | 100 (24) | 16 |
| Every faction's rules not applied | 3,759 | 545 (14.5%) | 161 (4%) | 2,760 (452) (73%) | 293 (8%) |

By kind, for the two factions' 399: stratagems 20 whole of 129, datasheet abilities 31 of 144, enhancements 10 of 86,
detachment rules 1 of 29, army rules 0 of 8. Detachment rules, the rules every game of a detachment uses, are almost
never read whole: they are long, with named mechanics and options.

**Checked by hand.**
- *The training set:* on the 44 stock rules the reader drafts what was written: 42 whole, with the record's blocks; the
  other two are two of the three records with a hand-written block (Black Crusade's count is unread; Hyper Adaptations'
  [PRECISION] grant on a critical hit is "needs"; Predatory Imperative reads whole by naming Hyper Adaptations).
- *Out of the training set, 24 rules the reader drafts whole* (a random sample of the two factions' catalogues): 19 would
  be the record a person writes. 5 would be wrong: an effect on a *selected enemy unit's* own attacks or Toughness
  (Hypnotic Gaze, Nurgle's Rot: the forms can't see who an effect lands on, and no `who` reaches a selected enemy unit
  yet), a duration the engine lacks ("until the start of your next Movement phase"), a move of D3+3" (the `move` step
  takes N or D6), an aura excluding battle-shocked units (no filter for it), and a rule that only works through another
  rule not yet applied (a Greater Daemon's "within your army's Shadow of Chaos"). About 1 in 5 drafts is wrong, and
  wrong in a way that applies silently once written (D-147: a rule is applied whole).
- *20 rules the reader reads in part:* 1 is only a reading gap (a form missing for a block that exists: "a successful
  unmodified Hit roll of 5+ scores a Critical Hit"); 16 need a new block or condition (a TARGET "hit by one or more of
  those attacks", sticky objectives, the Marks' keyword condition, "the first time this unit destroys", Lone Operative
  within 3", moving through models, a Blast count, ...); 3 are long tail (a new Spore Mines unit added, a charge
  declared out of phase, "an enemy unit it moved over").

**The verdict: a drafting tool doesn't pay off now.**
- At most about 13% of the remaining rules would come out drafted and right (16% drafted, four in five of them right),
  and those are the shortest rules, the cheapest to write by hand (a few minutes each, and each needs its tests anyway).
- Every draft still needs the hand check, because one in five is wrong in a way the engine would apply silently.
- The batch's cost was never the records' JSON: it was the engine's blocks (section 4). In batch 4.2 most rules (about
  three in four) need a new block case first; until the blocks exist, a drafting tool has nothing to draft into.

**What does pay off is the reader as a triage tool**, which it already is: it sorts every rule by the block it is
missing (section 7.2 is built from it), so a batch can be planned block first, and the review after each batch can
re-measure. It is kept as `tools/measure_sentence_forms.py` (question 4). **When to ask again:** after batch 4.2, when
the blocks cover the conditions and triggers of section 7.2, re-run it on Space Marines (595 distinct texts across the
twelve chapter catalogues; today 79 whole) and Necrons; if more than about half would be drafted whole, a drafting tool
(form to record skeleton, then the hand check and tests) would be worth a milestone.

## 6. The open items in one place

### 6.1 Own decisions worth the user's look

Each decision file's own decisions are listed in full in its own section (D-148 §9, D-149 §9, D-150 §11, D-151 §11,
D-152 §11, D-153 §11, D-154 §4, D-155 §3, D-156 §7). The ones that change play most, or that a later faction will meet:
- **D-147 / D-148:** a rule applied whole or not at all; army rules opt-in per game (off: byte for byte); 22.05 Plunging
  Fire's TOWERING clause on with army rules off (54 TOWERING datasheets, none in the stock lists); grantable weapon
  abilities limited to nine and core abilities to Feel No Pain, Stealth and Fights First until a rule needs more; D at
  least 1 once modified.
- **D-149:** "re-roll a ... of 1" mandatory and "you can" optional; a mandatory re-roll as the roller's own RollDice;
  a save "made for the bearer" only when the bearer alone takes the saves; `auto_decline` declining the rules' options.
- **D-150:** a player's mandatory rules before their optional window; a rule's own tests open no Command Re-roll or
  Insane Bravery window; Resilient Organism's D set to 0 final over D-148's floor; CP gained uncapped.
- **D-151:** 15.01.01's cost changes once per battle round for the army and on the core stratagems too; CHARACTER
  models neither revived nor returned; Adrenal Surge at the start of the Fight phase; D3+3 per Endless Swarm target.
- **D-152:** `ends_move` only for the Movement phase's moves and set-ups; a rule's move fires no `ends_move`; the Charge
  roll's +1 capped at 12; Bringers of Despair at the start of the Fight phase; the redeploy order (the Attacker first).
- **D-153:** Black Crusade's count checked per batch; Hive Predators' pool by roll order and resolved first; Death
  Frenzy's model out of play until its 4+.
- **D-154:** the allies rules typed from Wahapedia's text; BSData's keyword gaps left for the user (6.5).
- **D-155:** only a record's modifiers get a line on the cards; the cards window only for a human's decision.
- **D-156:** the chooser's horizon is the phase (a rule paying off later is declined); a CP worth 0.05 unit shares;
  positional answers (heals, returns, redeploys, rule moves, Overrun's Normal move) not weighed.

### 6.2 The manual mouse checks on Windows (one checklist)

A Strike Force custom battle with army rules on (Chaos Space Marines against Tyranids), checking:
- [ ] M145: the pre-game notice; a datasheet's labels.
- [ ] M146: the notice no longer lists Synapse, Onslaught and Guardian Organism; a battle-shock card in Synapse range
  (three dice).
- [ ] M147: the Legionaries fighting with a wound roll of 1 (the re-roll's card and its Roll button); a Hive Tyrant with
  Perfectly Adapted advancing (the window's "Perfectly Adapted: re-roll die 1" button).
- [ ] M148: a Legionaries unit selected to shoot ("Use Dark Pacts?", its Leadership test card, the choice's two
  buttons); the Focus of Hatred selection at the start of the Command phase; Shadow in the Warp's window.
- [ ] M149: the Shoot step's "LET THE GALAXY BURN" button and its card; "Use ENDLESS SWARM?" with Termagants below half
  strength (the D3+3 card, each "set up model N", "return no more models"); "Use RAPID REGENERATION?" when the Termagants
  are shot; a discounted button ("(0 CP, Will of the Hive Mind)").
- [ ] M150: "Use Skulking Horrors?" when a Chaos Space Marines unit ends a move within 8" of the Termagants (its D6 card,
  then the move); "MILLENNIA OF EXPERIENCE" after a Tyranids move; "BRINGERS OF DESPAIR" at the start of the Fight phase;
  "OVERRUN" and "Normal move instead of consolidating"; Alien Cunning's redeploy buttons.
- [ ] M151: the Hyper Adaptations choice (three named buttons); "BLACK CRUSADE" at the start of the Movement phase, then a
  Legionaries unit shooting after it Advanced; "PREDATORY IMPERATIVE" (the round-1 option has no button); "DEATH FRENZY"
  in the Fight phase (the fight on death card, then the forced fight).
- [ ] M153: the cards window beside "Use Dark Pacts?", "Use ENDLESS SWARM?" and the Shoot step; the Stratagems panel for
  each side (green usable now, grey why not, a card on hover); a hit roll's card at the focus (Focus of Hatred's
  re-roll), "Synapse: S +1" on the Termagants' wound roll, "3D6: need ..." on a battle-shock card; the shoot and fight
  menus' record lines; the Synapse ring (the "Aura" toggle, its tooltip, the marked models); a datasheet's "Army rules in
  effect now".
- [ ] With army rules off: none of the above appears.
- [ ] Optional: watch a bot game with army rules on (Dark Pacts, Despoilers, Contemptuous Disregard, Rapid Regeneration,
  Endless Swarm taken by the bot).
- [ ] Carried from Phase 3: the mouse checks of M140 (the builder for every faction) and M141 (importing a roster).

### 6.3 Wording issues noticed

- A window offering only a rule (Dark Pacts) has its decline button labelled "No stratagem" (seen in M153's screenshot
  `m153_userule_window.png`).
- With army rules off, a loaded save's melee pre-roll card says "shooting" (pre-existing; the fix changes the off view,
  so it waits for the user: D-155 §5).
- BSData spells "Hyper Adaptions"; the client's labels follow BSData (D-153).

### 6.4 The bot's next levers (D-156 §9)

- **The chooser's horizon: the turn instead of the phase.** Black Crusade (paid at the start of the Movement phase, its
  payoff in the Shooting phase) and the choices at the start of a battle round (Hyper Adaptations, Focus of Hatred) show
  no value at a phase's horizon. It costs about a phase's playout per extra phase; the p95 at Strike Force is 153–158 ms
  of M44's 500 ms budget.
- **Then re-measure `stratagem_discounts` and `rule_choices`** (+0 each of 400 games at the phase's horizon).
- **Positional answers** (heals, returns, redeploys, rule moves, Overrun's Normal move) take the first listed; batch 4.2
  adds more of them (set-ups from reserves by a rule, moves through models).
- **The arithmetic's leftovers** read the datasheets (objective outlook, escape losses, OC, W, the Charge roll bonus);
  none changed by a stock record, but batch 4.2's OC and Charge modifiers would.
- The slowest decisions at Strike Force (up to 5 s) are the move planner's, as before the batch.

### 6.5 Data issues and Phase 3's carried items

- BSData's keyword gaps the allies rules expose (D-154 §4, not corrected): Library - Titans offers Emperor's Children the
  Imperium Titans; Chief Librarian Mephiston and Kaius Konorius lack IMPERIUM, Traitor Enforcer and Chaos Cerastus Knight
  Acheron lack CHAOS, which blocks their armies' allies.
- The bearers' cross-check: 69 differences listed in `roster_data.md`, none applied.
- Carried from Phase 3 (`PLAN.md`, "Open for the user"): a real New Recruit export checked against M141's import; the
  spot-check of the researched hull footprints (M136) and the Titans' (M144); the corrections' sources (D-146 §1); the
  Cybernetica Datasmith, Lemartes and the Primaris Psyker (unreadable Feel No Pain) and the datasheets that don't load;
  the 10 enhancements BSData ties to a datasheet or a selection; Pactbound Zealots' "same Mark of Chaos" pairings (batch
  4.2); the Windows workflow's full run.

## 7. A proposed batch 4.2: the rest of Chaos Space Marines and Tyranids (a proposal)

**This is a proposal.** The user answers section 8 first; batch 4.2 is then planned with them in `PLAN.md`.

### 7.1 What is left

The two factions' **own** rules not applied (the allied units' rules in the Chaos Space Marines catalogue, 155
distinct texts from Chaos Daemons, Chaos Knights, the Titans and Unaligned Forces, are left with their own factions:
question 2). Distinct texts; a datasheet shared by catalogues counts once.

| Kind | Chaos Space Marines | Tyranids | Together |
|---|---:|---:|---:|
| Army rules (shared rules on some datasheets: Feeder Tendrils, Bio-minefield, Singular Purpose, ...) | 0 | 8 | 8 |
| Datasheet and wargear abilities | 87 | 60 | 147 |
| Detachment rules | 17 | 12 | 29 |
| Enhancements | 56 | 30 | 86 |
| Stratagems | 84 | 45 | 129 |
| **All** | **244** | **155** | **399** |

Chaos Space Marines' army rules (Dark Pacts, Lord of Chaos) are applied; the 15 detachments left (Veterans of the Long
War and Cabal of Chaos are done):

| Detachment | Rules | Enhancements | Stratagems | Read whole by the reader |
|---|---:|---:|---:|---:|
| Pactbound Zealots (needs the Marks of Chaos: D-147 1.1) | 1 | 4 | 6 | 2 |
| Deceptors | 1 | 4 | 6 | 1 |
| Renegade Raiders | 1 | 4 | 6 | 1 |
| Dread Talons | 1 | 4 | 6 | 1 |
| Fellhammer Siege-host | 1 | 4 | 6 | 1 |
| Chaos Cult | 1 | 4 | 6 | 1 |
| Soulforged Warpack | 1 | 4 | 6 | 1 |
| Creations of Bile | 1 | 4 | 6 | 3 |
| Nightmare Hunt | 1 | 4 | 6 | 1 |
| Huron's Marauders | 1 | 4 | 6 | 1 |
| Renegade Warband | 3 | 4 | 6 | 4 |
| Warpstrike Champions | 1 | 4 | 6 | 1 |
| Cult of the Arkifane | 1 | 4 | 6 | 4 |
| Devotees of Destruction | 1 | 2 | 3 | 0 |
| Murdertalon Raiders | 1 | 2 | 3 | 1 |

The Tyranids' 9 left (Invasion Fleet is done):

| Detachment | Rules | Enhancements | Stratagems | Read whole by the reader |
|---|---:|---:|---:|---:|
| Assimilation Swarm | 1 | 4 | 6 | 0 |
| Crusher Stampede | 1 | 4 | 6 | 1 |
| Synaptic Nexus | 1 | 4 | 6 | 1 |
| Unending Swarm | 1 | 4 | 6 | 1 |
| Vanguard Onslaught | 2 | 4 | 6 | 0 |
| Subterranean Assault | 2 | 4 | 6 | 3 |
| Warrior Bioform Onslaught | 1 | 2 | 3 | 0 |
| Ambush Predators | 2 | 2 | 3 | 1 |
| Talons of the Norn Queen | 2 | 2 | 3 | 1 |

The Tyranids' 13 detachment rules left hold 12 distinct texts. BSData offers 17 Chaos Space Marines and 10 Tyranids
detachments; Wahapedia lists 20 and 14. The detachments are
BSData's (D-147); the others are not offered by our catalogues.

**Datasheets that don't load** (the roadmap's "a faction is done when its datasheets ... are covered"): Chaos Space
Marines 6 (Chaos Land Raider, Chaos Predator Annihilator and Destructor, Chaos Vindicator, Khorne Lord of Skulls,
Noctilith Crown: hulls without a sourced footprint); Tyranids 5 (Harridan, Hierophant, Sporocyst, and the Macro and
Prime Organism [Crucible]: hulls), and the Norn Assimilator's Toxinjecter Harpoon is refused ([HARPOONED] unknown).

### 7.2 The blocks still missing

From the reader's "needs" over the 400 and the unread clauses grouped by subject (a rule can be in more than one row):

| Missing | Rules (about) | Examples |
|---|---:|---|
| Conditions on an attack's target or the unit itself: below Starting or Half-strength, battle-shocked, wounded, charged / advanced / remained stationary this turn, within range of an objective (the unit's own), wholly within N" of a zone, the unit's own keywords (the Marks of Chaos) | 50 | Pick Them Off, Trophy Takers, Dread Reaver, Skinshift |
| Who an effect lands on: a selected friendly or enemy unit's own attacks or characteristics, beyond today's attack-target filter | 20 | Hypnotic Gaze, Nurgle's Rot, Master of Mechanisms |
| Durations: until the start of your next turn or of a named phase | 10 | Nurgle's Rot |
| Triggers: has fought, destroyed by this unit, this unit's model destroyed, set up (ingress, Deep Strike, disembarking), a Charge move ends, Advance or Fall Back, a charge declared, 08.03's Battle-shock step, the Reinforcements step, an enemy unit's test | 40 | Eye of the Gods, Grisly Spectacle, Terror from the Deep |
| Reserves and set-up: into strategic reserves by a rule (20.02), set-up distances and timing, "cannot be set up within N"" | 38 | Invisible Hunter, Warp Portals, Helm of All-Seeing |
| Moves: through models or terrain, surge moves from a rule, a Normal move of D3+3", pile-in and consolidation distances, a charge out of phase | 30 | Untrammelled Ferocity, Scuttling Walker, To the Favoured the Spoils |
| Grants: Lone Operative, Infiltrators, Scouts, Deep Strike; [PRECISION], [HAZARDOUS], [ANTI-X], [INDIRECT FIRE]; an invulnerable save against one attack type; the benefit of cover removed; not eligible to charge or shoot | 30 | Lord of Chaos (Daemon Prince), Burning Spray |
| Stratagems and CP: a cost increase on the opponent's stratagem, a core stratagem's use changed for a unit (0CP, again this phase) | 15 | Malign Presence, Pheromone Trail, Pouncing Leap |
| Objectives: sticky control ("remains under your control until ..."), a rule's objective-range condition | 16 | Tyrannoformed, Warp-tainted |
| A rule changing another rule (a Dark Pact's test, Synapse membership of selected units, Shadow in the Warp's test) | 20 | Debt to the Soulforge, Neuroloids, Psychic Terror |
| Long tail: new units added to the army (Spore Mines, Ripper Swarms), "moved over during that move", models treated as fewer for [BLAST], a weapon's own unknown ability ([HARPOONED]) | 15–25 | Spore Mine Cysts, Parasitic Infection, Flying Horror |

### 7.3 The milestones (proposed)

Block first, as batch 4.1 was: each engine milestone builds block cases with test-only records, then the faction
milestones write the records.

1. **M156: the survey and the design of batch 4.2** (xhigh, plan mode). Every one of the 400 classified by block, case
   and milestone (the reader's triage checked by hand), the new block cases' vocabulary fixed (conditions, `who`,
   durations, triggers, permissions), and the long tail named.
2. **M157: conditions, subjects and durations** (xhigh). Unit and target conditions (strength, battle-shocked, wounded,
   this turn's moves, objective range, zones, the unit's own keywords), an effect on a selected friendly or enemy unit,
   the missing durations.
3. **M158: triggers** (xhigh). Has fought, destroyed by this unit and this unit's models destroyed, set up, a Charge
   move's end, Advance and Fall Back, a charge declared, 08.03's Battle-shock step, the Reinforcements step, a test
   taken.
4. **M159: reserves, set-up and moves** (xhigh). Into strategic reserves by a rule, set-up permissions, moving through
   models and terrain, surge moves by a rule, dice distances, pile-in and consolidation distances.
5. **M160: grants, stratagems and objectives** (high). The core abilities and weapon abilities granted, invulnerable
   saves by attack type, cover removed, ineligibility, cost increases and core stratagems' uses changed, sticky
   objectives (14.03's secured objectives as a rule's effect).
6. **M161: the Marks of Chaos and the Chaos Space Marines' detachments, part 1** (high). Marks as list building
   (BSData's hidden "Mark of Chaos" group, D-147 1.1) with Pactbound Zealots' pairings (D-139), and the detachment rules
   with their enhancements and stratagems for about half the detachments.
7. **M162: the Chaos Space Marines' detachments, part 2** (high). The other half.
8. **M163: the Chaos Space Marines' datasheet abilities** (high), and its 6 hull datasheets (sourced footprints, the
   user's spot-check).
9. **M164: the Tyranids' detachments** (high).
10. **M165: the Tyranids' datasheet abilities and shared rules** (high), the hulls, and [HARPOONED].
11. **M166: the long tail of both** (xhigh): new units added to the army, a charge out of phase, the rest named by M156.
12. **M167: the client and the bot** (xhigh): words for every new block case, the new positional decisions, the chooser's
    turn horizon and re-measuring the off keys (section 6.4).
13. **M168: the review** (high): coverage, soaks, the reader re-measured, batch 4.3 proposed.

### 7.4 What "done" means

The roadmap's "a faction is done when", for each of the two factions:
- every datasheet loads (the 11 above included) and every datasheet ability, army rule, detachment rule, enhancement
  and stratagem the faction's catalogue offers is applied, by a record or a hand-written rule, and tested (`AR_*`);
- with army rules on, a bot-against-bot game with each of its detachments (15 + 9 left, 26 in all) runs to the end clean,
  and the soak with army rules on stays clean for every faction;
- with army rules off every game plays byte for byte as before (the identity set), and the army-rules identity set is
  re-recorded where play changes by design;
- the coverage table shows both factions' own rules with nothing "not applied".

### 7.5 Risks

- **Volume.** About 400 rules (399 distinct texts) against 4.1's 44, and most need a new block case. 13 milestones is an estimate; the
  survey (M156) may move rules between milestones, as 4.1 moved six.
- **The off path.** Every block case touches core's hot paths (conditions read per attack, triggers at every moment).
  Each must cost nothing with army rules off and keep the identity set byte for byte.
- **The bot.** More rules whose payoff is later in the turn (the phase's horizon declines them), more positional
  decisions taking the first listed; decision times at Strike Force with every detachment's rules.
- **Texts.** BSData's and Wahapedia's texts differ in places (detachment counts above; stratagems are Wahapedia's only).
  A record follows its source and a correction needs a source (D-146).
- **Hull footprints.** Six Chaos Space Marines and three Tyranids hulls need sourced sizes and the user's spot-check.
- **Build time and disk.** A full rebuild takes 40+ minutes at `-j4` and the disk is tight (about 9 GB free).

## 8. The open questions for the user

*Answered by the user on 2026-12-14: every recommendation taken except question 2, where the allied units' rules
are included in batch 4.2. Batch 4.2 is planned in `PLAN.md`.*

1. **Batch 4.2's scope: both factions in one batch, or one at a time?**
   - (a) Both, block first (section 7.3: 13 milestones).
   - (b) Tyranids first (155 rules, 9 detachments), then Chaos Space Marines in batch 4.3.
   - (c) Chaos Space Marines first (244 rules, 15 detachments).
   - *Recommendation: (a).* The blocks are shared; doing both lets each block case serve both factions' records, and
     the order the user gave puts them together.
2. **The allied units' rules in the Chaos Space Marines catalogue** (155 distinct texts: Chaos Daemons, Chaos Knights,
   the Titans, Unaligned Forces).
   - (a) Leave them to their own factions (Chaos Knights are fifth in the order); a Chaos Space Marines army with allies
     keeps their rules "not applied" in the notice.
   - (b) Include them in batch 4.2.
   - *Recommendation: (a).* "A faction is done" then means its own datasheets.
3. **The datasheets that don't load** (Chaos Space Marines 6 hulls, Tyranids 3 hulls and 2 Crucible organisms, the Norn
   Assimilator's [HARPOONED]).
   - (a) Source the hull footprints in batch 4.2 (as M136 and M144 did), for the user's spot-check.
   - (b) Leave them; the factions are "done" without them.
   - *Recommendation: (a)*, since the roadmap's "done" counts every datasheet; the Crucible organisms only if the user
     counts Crucible content in (question 5).
4. **The sentence-form reader.**
   - (a) Keep `tools/measure_sentence_forms.py` as a triage tool (no drafting tool), re-run at each batch's review.
   - (b) Build a drafting tool now (form to record skeleton).
   - (c) Delete the script.
   - *Recommendation: (a);* ask again after batch 4.2 (section 5).
5. **Crucible content** (the Tyranids' "Crucible" army rule and the [Crucible] datasheets: "A CHARACTER created using
   Crucible rules has the Crucible ability ...").
   - (a) Out, as Crusade content is (the roadmap's "any army" excludes Crusade).
   - (b) In.
   - *Recommendation: (a),* unless the user plays it.
6. **The Marks of Chaos.** BSData hides the Mark of Chaos wargear group unless the army has Pactbound Zealots (D-147
   1.1); Pactbound Zealots' rule and the "same Mark of Chaos" pairings (D-139) need it.
   - (a) In batch 4.2 (M161): the marks as list building, the KHORNE / NURGLE / ... keyword they give, and the stratagems'
     "if your unit is a KHORNE unit" riders.
   - (b) Later.
   - *Recommendation: (a);* 9 of the reader's "needs" are the Marks' riders.
7. **The bot's turn horizon.**
   - (a) In batch 4.2's client-and-bot milestone (M167), then re-measure `stratagem_discounts` and `rule_choices`.
   - (b) In Phase 5.
   - *Recommendation: (a);* batch 4.2 adds many rules whose payoff is later in the turn.
8. **The own decisions of D-147 to D-156** (section 6.1).
   - (a) Accept them and start batch 4.2, the shortlist kept open in `PLAN.md`.
   - (b) Review them first (an outside opinion, as Phase 3's review did).
   - *Recommendation: (a);* none blocks batch 4.2, and each can be changed later behind the records.
9. **The two client slips that change the off view** (the decline button's "No stratagem" when a window offers only a
   rule; a loaded save's melee pre-roll card saying "shooting" with army rules off).
   - (a) Fix both in batch 4.2's client milestone (the off view changes by those two words).
   - (b) Leave them.
   - *Recommendation: (a).*
10. **BSData's keyword gaps** (6.5: Emperor's Children's Titans; Mephiston, Kaius Konorius without IMPERIUM; Traitor
    Enforcer, Chaos Cerastus Knight Acheron without CHAOS).
    - (a) Correct them through the corrections table (each with Wahapedia's keywords as its source).
    - (b) Leave them listed.
    - *Recommendation: (a),* in batch 4.2's first milestone (they block legal armies' allies).
11. **The matrix with army rules on** (section 2's finding: the arena's matrix strips each stock list's roster, so
    `--matrix 1 --army-rules 1` plays no army rule; the random rosters' pack games playing the same with army rules
    on and off was a loader bug, fixed at the batch's end: section 2).
    - (a) Keep each stock list's army faction and detachments on the matrix, with the pack's force disposition
      overriding the roster's, so mission-pack games play army rules in the arena and the army-rules identity set's
      matrix entry means something.
    - (b) Drop the matrix entry from the army-rules identity set and rely on `--mission-pack roster` with random rosters
      (the soak's pack games) for army rules on the mission pack.
    - *Recommendation: (a),* in batch 4.2's first milestone (a small arena change; the army-rules identity set's matrix
      entry is re-recorded). The stock lists are the ones whose rules are all applied, so they are the lists that show
      whether army rules play right on the pack's missions; random rosters apply few rules (most of every other
      faction's rules are not applied yet) and change from run to run.
