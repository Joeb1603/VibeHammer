# VibeHammer Development Plan

Goal for V1: a Windows `.exe` where two people play Intercessor Squad (5) vs Termagants (10) hotseat on a
24"x24" board, through the full turn sequence (Command, Movement, Shooting, Charge, Fight, End of Turn),
following the 11th edition core rules. The rules come from `docs/rules/` and the units from `data/`.

Architecture, conventions and rules-lookup policy are in `CLAUDE.md`. This file is the order of work.

## How to run each milestone

1. `/clear`, then set the effort level shown for the milestone (e.g. `/effort high`).
2. If the milestone says **Plan mode**, enter plan mode (Shift+Tab) and paste the prompt. Review the design before approving.
3. Paste the prompt. Claude reads the listed rule files first.
4. The milestone is done when every acceptance check passes and `ctest` is green. Then ask Claude to commit.

Keep sessions small:
- Read only the current milestone's section of this file, and the decisions it cites (`docs/decisions/D-NNN.md`).
- `/clear` between milestones, batches included: a batch is approved up front, each milestone gets a fresh session.
- While iterating, run the tests for the work at hand (`ctest --preset debug -R <milestone or rule>`); run the full
  `ctest`, arena runs and `--per-game` checks once, at the end.

### Effort levels

| Level | Use for |
|---|---|
| `medium` | Scaffolding, wiring, UI layout, data plumbing: well-specified work with few rule subtleties. |
| `high` | Ordinary rules implementation: one rule area with clear text and good test coverage. |
| `xhigh` | Rule areas with many interacting clauses, "if possible" constraints, or alternating-player flow. |
| `max` | Core architecture decisions that everything else builds on. Use it sparingly. |

If your Claude Code version doesn't have `/effort`, put "think hard" (for high) or "ultrathink" (for xhigh/max) in the prompt.

---

## Done so far

V1 (M0–M13) and the post-V1 milestones M14–M105 are done. Their full text (prompts, acceptance checks, results and open
items) is in `docs/plan_archive.md`; read a section there only when the current milestone needs it. Still open from
M97 and M98: the manual mouse checks on Windows (M94–M98), Explosives' CP against a later Command Re-roll, the
thresholds, and Explosives in the Start and End of Shooting phase steps.
Open items still carried are listed under "Later" below.

| Milestone | Title |
|---|---|
| M0 | Source material |
| M1 | Build skeleton |
| M2 | Core types, data loading, serialization |
| M3 | Geometry |
| M4 | Dice and the attack sequence (pure functions) |
| M5 | Game flow, PendingDecision and the action engine |
| M6 | Read-only 2D viewer |
| M7 | Movement phase |
| M8 | Shooting phase |
| M9 | Charge phase |
| M10 | Fight phase |
| M11 | Command phase, battle-shock, end of turn, game end |
| M12 | Interactive client |
| M13 | Save, load and replay polish |
| M14 | Close formation and no-overlap model moves |
| M15 | Client UI improvements |
| M16 | Click-on-the-board interaction |
| M17 | Action bar under the phase bar |
| M18 | Custom shots after picking the target |
| M19 | Target-then-weapon fights and custom casualty order |
| M20 | Dice roll pop-ups |
| M21 | Datasheet windows |
| M22 | Measuring ruler |
| M23 | Skip steps with nothing to do |
| M24 | Explain weapon abilities and keywords |
| M25 | Quality-of-life fixes |
| M26 | Undo by input, and "Undo last step" in a move |
| M27 | Per-model reach area |
| M28 | Movement area follow-ups, Cancel fixes, click-to-remove for coherency |
| M29 | Selection that follows the board; blocked paths shaded |
| M30 | Cancel on every click menu, kept advance roll, charge-move area |
| M31 | Skip pile-ins and consolidations too small to matter |
| M32 | Near base contact counts for step skipping |
| M33 | Skip moves that can only get marginally closer |
| M34 | Auto move for pile-ins and consolidations |
| M35 | Pick casualties on the board |
| M36 | Fix illegal moves |
| M37 | Engagement Range in the movement area; no Roll for rolls with no dice |
| M38 | Start screen and saved settings |
| M39 | Bot framework, driver, baseline bot, arena |
| M40 | Odds and threat analysis |
| M41 | Shooting, defensive and fight decisions (level Normal) |
| M42 | Charge planner |
| M43 | Movement planner and whole-turn plan |
| M44 | Game-aware evaluator, lookahead, tuning (level Hard) (open items) |
| M45 | Bot polish, packaging, docs |
| M46 | Bots pile in and consolidate when it costs nothing |
| M47 | Default casualty order: furthest from the action first, keeping coherency (open items) |
| M48 | Bot pacing and Pause in the sidebar |
| M49 | The Roll button only when the bot's dice wait for a click |
| M50 | Short ring legend, full text on hover |
| M51 | Bot dice follow Pause; no auto-dice setting |
| M52 | Release workflow, first GitHub release v0.1.0 |
| M53 | Scenario format for several units; the 44"x60" scenario |
| M54 | Speed for big games, with no change in play |
| M55 | Per-unit tint and board labels |
| M56 | Easy and Normal across several units |
| M57 | Hard across several units |
| M58 | Tuning, bot-game replay, docs |
| M59 | Fetch tool fixes and the nine new datasheets |
| M60 | Unknown abilities refused; Hazardous, Sustained Hits, Extra Attacks; mixed-loadout default plans |
| M61 | [TWIN-LINKED] with a re-roll decision |
| M62 | Random characteristics |
| M63 | Monsters and vehicles (17.01, 17.03) |
| M64 | Oval geometry kernel |
| M65 | Oval bases in the engine |
| M66 | Oval bases in the client and bots; big-base polish |
| M67 | The portrait scenario and the points tiebreak |
| M68 | Easy and Normal for the new units |
| M69 | Hard for the new units |
| M70 | Bot-game replay, docs, final verification |
| M71 | List-building data from BSData |
| M72 | Army lists, auto-layout, arena flags |
| M73 | Bots on custom armies (open items) |
| M74 | Deployment step in the engine |
| M75 | Army builder screen |
| M76 | Hand deployment in the client |
| M77 | Bot deployment heuristic, final verification, docs, PR (open items) |
| M78 | Measuring teamwork |
| M79 | The army plan (Normal) |
| M80 | Normal moves as a group |
| M81 | Focus fire and joint charges (Normal) |
| M82 | Hard on the army plan |
| M83 | Tuning, replays, docs, pull request |
| M84 | Docs housekeeping |
| M85 | One bot |
| M86 | Objectives and a mission |
| M87 | The bot plays for objectives (open items) |
| M88 | Terrain in 2D |
| M89 | The bot plays for cover (open items) |
| M90 | Objective Consolidation and [IGNORES COVER] |
| M91 | The bot plays terrain and objectives in every phase (open items) |
| M92 | The app-only rules audit |
| M93 | M92's open items |
| M94 | Engine-paced dice rolls (open items) |
| M95 | Reaction windows, Command Points and the first stratagems (open items) |
| M96 | Fire Overwatch with Snap Shooting, Heroic Intervention and Counteroffensive (open items) |
| M97 | Explosives and Crushing Impact (open items) |
| M98 | M97's open items: the selection on the board, Crushing Impact in the charge planning (open items) |
| M99 | [ANTI-X Y+], [DEVASTATING WOUNDS], [MELTA X] and [LANCE] (open items, one for the user) |
| M100 | [LETHAL HITS], [PSYCHIC], [CLEAVE X], [ONE SHOT] and the keyword-conditioned abilities (open items) |
| M101 | [INDIRECT FIRE] with Indirect Shooting, and [PRECISION] (open items) |
| M102 | The weapon leftovers: a random X, a melee weapon's random A, 24.23's choice (open items) |
| M103 | Unit core abilities as data (open items) |
| M104 | Feel No Pain and Deadly Demise (open items) |
| M105 | Stealth, Lone Operative and Fights First (open items) |

---

## Phase 1 of the roadmap: the batch (M99 onwards)

The user asked on 2026-11-27 for the roadmap's Phase 1 ("finish the core rules", `docs/roadmap.md`) to be worked
through without questions: "Continue as far as possible by yourself. Don't take my input, and ignore stuff in the rules
that say you need it ... make a note of any decisions you make yourself". So for this batch:
- each milestone is added here by Claude and started without the user's agreement;
- a rule the text leaves open is decided by Claude, conservatively, and recorded in that milestone's decision file under
  "own decision" for the user's review (instead of "stop and ask");
- everything else in `CLAUDE.md` holds: the rules text is read first, nothing is implemented from memory, every rule has
  tests named after it, no test is skipped, deleted or weakened, and each milestone ends green, committed and merged.

The order follows the roadmap (what unlocks the most datasheets first): the weapon abilities (M99 onwards), then the
unit core abilities, then the rule sections 16 to 23.

**The batch, in order.** Done: M99 (D-101), M100 (D-102), M101 (D-103): every weapon ability of section 24; M102
(D-104): the weapon leftovers, so no profile is refused for a core ability; M103 (D-105): unit core abilities as data;
M104 (D-106): Feel No Pain and Deadly Demise; M105 (D-107): Stealth, Lone Operative and Fights First; M106 (D-108):
Scouts with the Resolve Pre-battle Abilities step, and Infiltrators. Still to do, one milestone per session (`/clear` between them). Each gets
its full section here (scope, rules, design, acceptance) when it starts, its decision file, tests named after its
rules, a replay, the full `ctest` and the arena's identity set (`docs/dev/bot_arena.md`), then a PR merged into `main`. Rule numbers are in `docs/rules/00_index.md`.
1. **M102: the weapon leftovers** ✅ (D-104). A random X ("[SUSTAINED HITS D3]", "[RAPID FIRE D3]": 17 BSData profiles), a random A
   on a melee weapon (rolled before 04.02's split; 3 profiles), and the choice of 24.23 for a profile with both
   [LETHAL HITS] and [DEVASTATING WOUNDS] (D-102). After it no weapon profile is refused.
2. **M103: unit core abilities as data** ✅ (D-105). `tools/fetch_bsdata.py` reads the X of core abilities from BSData's name
   modifiers ("Deadly Demise" + "D6", "Feel No Pain 5+", "Scouts 6\"", "Firing Deck 2", "Lone Operative"), and the
   Chameleonic Stealth condition (D-070). Core gains typed unit abilities beside the text (24.01, 24.02 Duplicated
   Abilities, the app's 24.01.01). `data/units/` regenerated from the pinned commit; no play change (identity set).
3. **M104: Feel No Pain (24.12) and Deadly Demise (24.08)** ✅ (D-106). A roll per wound that would be lost (a RollDice step and
   Command Re-roll's window); Deadly Demise's roll when a model is destroyed and its mortal wounds on every unit within
   6" (06.02, app 05.04.04: after the attacking unit's attacks).
4. **M105: Stealth (24.33), Lone Operative (24.24) and Fights First as a datasheet ability (24.13, 12.04)** ✅ (D-107).
5. **M106: Scouts and the Scout move (24.31, 24.32) and Infiltrators (24.20)** ✅ (D-108): the Resolve Pre-battle
   Abilities step after deployment (D-081), for the engine, the client's hand set-up and the bot; format-6 replays.
6. **M107: Leader, Support and Attached Units (19, 24.22, 24.34):** forming them in the army builder and at set-up,
   19.02's allocation (bodyguards first, then CHARACTER groups) with [PRECISION] (D-103), 19.03 keywords per model
   (app 02.05.01), 19.04 abilities; the app's 05.02.01 (the bodyguard's T).
7. **M108: Actions (16).** Starting, completing and interrupting an action; "not eligible to start an action" after
   shooting (10.04-10.07). No mission uses one yet: tested with a test-only action.
8. **M109: Secured objectives (14.03)** beyond state: what secures and what loses it.
9. **M110: Strategic Reserves (20) with Deep Strike (24.09) and Rapid Ingress (15.07):** placing units in reserve at
    set-up, arriving from battle round 2, the ingress move; Scouts' reserve option (24.31).
10. **M111: Transports (18) with Firing Deck (24.14):** capacity, embarking, disembarking and its moves, the emergency
    disembark when the transport is destroyed (before Deadly Demise, 24.08's example); Scouts in a DEDICATED
    TRANSPORT (24.31).
11. **M112: Epic Challenge (15.03) and Smokescreen (15.10):** the last core stratagems (attached units, SMOKE units).
12. **M113: Flying and Surging (21) in 2D, and Hover (24.17).** The height parts stay `TODO(z)` (D-087).
13. **M114: Aircraft (23).**
14. **M115: FRAME (17.02) and Super-Heavy Walker (24.35):** the fetch tool's "Hull" bases.
15. **M116: Strike Force (25.03):** 2,000-point lists, unit limits, the bot's time budgets re-measured.
16. **M117: the coverage check.** Every one of the 156 rule numbers has tests or a decision saying why not (the z-axis
    rules, 22.01-22.04's effect layer of Phase 4). Phase 1 is then done; the roadmap's Phase 2 (missions) follows.

The order may change when a milestone finds a dependency; say so in the milestone's section. Open for the user from
M99 to M106: the M77 deployment bound (M99's open items) and each decision file's "own decision" marks.

---

## M106: Scouts and the Scout move (24.31, 24.32) and Infiltrators (24.20): the Resolve Pre-battle Abilities step (D-108) ✅ (done; the manual mouse checks open)

**Effort:** xhigh (a new step between deployment and battle round 1 with alternating players, a move type, a set-up
rule, a replay format, the bot and the client).
**Plan mode:** no (the batch above).
**Scope:** two more unit core abilities applied (D-105 made them data):
- **Infiltrators (24.20):** in the deployment step (D-081) a unit whose every model has it can also be set up anywhere
  on the battlefield more than 8" horizontally from the opponent's deployment zone and every enemy unit: core's
  validation and its proposal (the scan goes past the zone when the zone has no spot), the client's hand set-up (the
  allowed area drawn), the bot's heuristic.
- **Scouts X" and the scout move (24.31, 24.32):** after deployment (by hand or by formation), the Resolve Pre-battle
  Abilities step: each unit with Scouts wholly within its deployment zone can make a scout move of up to X" (24.02's
  instance, D-105), ending more than 8" horizontally from every enemy unit; the players alternate one unit at a time,
  starting with the player who takes the first turn (01.03.02, the app's FAQ Q54 and the event companion's step 11).
  The movement editor makes the move in the client, the bot plans it with its Normal-move planner.
- Unreadable instances refused at load (as D-106 and D-107), saves and replays in a new format 6 (older files meet the
  new step: the Genestealers have Scouts 8"), the help marked as in the game.
Not here: Scouts' strategic reserves option (M110, `TODO(M110)`) and its DEDICATED TRANSPORT clause (M111,
`TODO(M111)`); 03.02.03 Redeployments (no rule redeploys yet). No datasheet has Infiltrators (tested on stand-ins);
the Genestealers have Scouts 8", so every game with them meets the new step.

**Rules:** 24.20, 24.31, 24.32, 24.02 (D-105's Scouts rule), 03.01 (Moving Units, Ending a Move), 03.02 (Set Up) and
the app's 03.02.01-03.02.03, 03.03, 03.04, 01.03 and the app's 01.03.02 Rules Sequencing, 01.04 and the app's
01.04.01 (D-009), the Rules Appendix FAQ (scout moves come after Declare Battle Formations, before Begin the Battle),
the app's FAQ Q54, the event companion's mission sequence (`docs/gdmissions/tournament_companion.md`, steps 8 to 12),
13 (terrain in moves, D-087), 24.16 [HEAVY]. Decisions: D-004, D-007, D-009, D-024, D-054, D-064, D-074, D-081,
D-082, D-087, D-090, D-095-D-099, D-105-D-107, D-108.

**Design** (D-108 has the full text)
- *Stage and state:* `Stage::PreBattle` (appended after `Deploy`; rule 24.31; nobody's turn, so the first-turn side is
  the active player, 01.03). Entered after the last set-up (or at `start_game` for fixed formations) when a unit can
  make a scout move; otherwise battle round 1 starts exactly as before. `FlowState::pre_battle`: the units still to
  resolve (id order) and each side's count resolved; omitted from JSON when absent. D-007's wipe-out check waits for
  battle round 1, as in `Deploy`.
- *Decision and actions:* `decision::PreBattleAbilities` for the side whose turn it is to resolve one (alternating
  from the first-turn side, then the rest for the side with units left), answered by `action::SkipScoutMove{unit}`
  (listed first) or `action::StartScoutMove{unit}`. A scout move is `MoveType::Scout` through the usual MoveModels
  (ProposeModelMove, CommitUnitMove, ResetUnitMove): up to X", 03.01's limits and terrain, and on commit 03.01 Ending
  a Move plus 24.32 After Moving (every model more than 8" from every enemy model). A reverted or reset move leaves the
  unit to resolve (03.02.01). A committed scout move sets no turn flag (24.16 [HEAVY]'s "this turn" is a battle turn).
- *Infiltrators:* `set_up_problems` takes a unit with the ability as set up wholly within its own zone or with every
  model more than 8" from the opponent's zone and every enemy model (on the battlefield, unengaged, coherent, off
  terrain as before); `propose_set_up`'s slot is the zone's, and its scan continues past the zone front for such a
  unit. `infiltrators_area` gives the client and the bots the area.
- *Unreadable instances:* Scouts and Infiltrators join D-106/D-107's refusal at load; a state that has one anyway
  reports `UnreadableAbility` when the step is considered (Scouts) or the unit is set up (Infiltrators) and applies none.
- *Saves and replays:* **format 6.** An older file (formats 1 to 5) meets the PreBattle decision it never recorded:
  it is converted by skipping every scout move there (the deciding side's lowest unit id first), so it plays the game
  it recorded. Files that don't meet the step are unchanged; only the replays and pins whose checks need it are
  regenerated, each checked against `git show HEAD:`.
- *Bots:* `scout` (0 or 1): the bot plans each scout move with its Normal-move planner (the move score at the 8"
  limit) and makes it when it beats staying; at 0 it skips every one. `infiltrate` (0 or 1): an Infiltrators unit that
  isn't a long-range shooter is nudged past its zone towards the enemy. Each measured by D-092's head-to-head; a key is
  on by default only if it measures better.
- *Client:* the PreBattle decision's buttons (Scout move / No scout move per unit) and the movement editor for the move
  (its 8" rings round the enemy models), the phase bar ("Resolve Pre-battle Abilities (before battle round 1)"), the
  log lines; in hand deployment an Infiltrators unit's allowed area is drawn; the help of 24.20 and 24.31 marked as in
  the game.

**Acceptance**
- [x] **Infiltrators:** set up outside the zone more than 8" from the enemy zone and units, refused within 8" of
  either, in the zone as before, the scan past the zone, unreadable refused. `R24_20_Infiltrators`.
- [x] **Scouts:** the step after deployment and after formations, none without a Scouts unit, alternation from the
  first-turn side, the X" limit, 8" from enemy units, wholly within the zone to be eligible, skip, reset and revert,
  no [HEAVY] flag, terrain, unreadable refused and reported. `R24_31_Scouts`, `R24_32_ScoutMove`, `R01_03_ActivePlayer`.
- [x] **Serialization:** the new stage, decision, actions, events, move type and `pre_battle` round trip; older files
  load byte for byte. `D108_Serialization`.
- [x] **Format 6:** older files converted with skips only; saves load. `D108_Replays`, `M106_ScoutMove`.
- [x] **Client:** `M106_*` client tests (buttons, the editor's move, the area, the phase bar, the help, the session's
  automatic skip).
- [x] **Bots:** `M106_*` ai tests (scout moves that stand, the skip at 0, Infiltrators' placement, clean games).
- [x] **Replay:** `m106_scouts_infiltrators.json` (`D108_Replay`).
- [x] **Identity set:** the runs without a Scouts or Infiltrators unit identical to the M105 binary; the others
  changed on purpose and clean.
- [x] **Full `ctest`** green.

**Results** (D-108 part 8 has them)
- *Rules and client:* `R24_31_Scouts` (9 tests), `R24_32_ScoutMove` (7), `R01_03_ActivePlayer` (1),
  `R24_20_Infiltrators` (6), `D108_*` (7); `M106_*` (6 client tests, 5 bot tests).
- *Replays:* no existing file changed: every one stays byte for byte as format 5 and plays its recorded game through
  the conversion (the scout moves skipped). New `m106_scouts_infiltrators.json` (format 6, seed 106, 29 steps).
- *The bots:* with `scout` at 0 all thirteen arena runs (2,600 games) are identical to the M105 binary in every field
  but `steps` and `actions`, all clean (1,360 games identical in every field; 1,240 gained one or two skip steps).
  Head-to-heads: `scout` +22 in 400 as a plain key but worse going second, so the bot scouts only when taking the
  first turn: +34, on by default; `infiltrate` -34, off. At the defaults twelve of the thirteen runs play as with
  `scout` at 0; the terrain scenario with Side B first changes on purpose (the Tyranids won 118 of 200 instead of 100);
  all clean.
- *Tests:* The full `ctest` passes, 1,943 of 1,943 (Linux, Ninja/GCC).

**Open items.**
- **For the user:** D-108's own decisions (the alternation from the first-turn player, FAQ Q54, over 01.03.02's
  all-then-all; the first-turn player active throughout; no [HEAVY] flag after a scout move; D-007 waiting for battle
  round 1; Infiltrators per unit; the scan past the zone; older files kept and converted; the session's automatic skip
  for a bot that makes no scout move; the bot scouting only when taking the first turn, on by default).
- The bot scouts only when taking the first turn (going second measured worse); `infiltrate` was measured on a
  stand-in only.
- Scouts from strategic reserves (M110), in a DEDICATED TRANSPORT (M111) and in attached units (M107); 03.02.03
  Redeployments.
- The manual checks by mouse on Windows: the step's buttons, a scout move by drag, the Infiltrators area by hand.

---

## Later (post-V1, rough order)
The long-range map from here to a full game with any army on any mission (phases, order, open questions) is
`docs/roadmap.md`. The items below are the nearer, smaller ones; each roadmap item still becomes a milestone here first.

- **Dice pop-up polish:** done in M95 (a shown critical die has a gold border).
- **Engine-paced dice rolls (Option 2 of M20):** done in M94 (D-095).
0. **Deployment step:** done in M74 (engine), M76 (client) and M77 (the bots' heuristic), in the custom-battles batch
   (M71–M77). What is left of it is under item 5, "Open items carried from M71–M77".
1. **Terrain** (13): 2D terrain is M88 (D-087–D-089), and the bot's use of it is M89 (D-090). Still to do: the z axis
   (13.06 Moving Vertically and upper surfaces, 13.11 gaps above 3", 22.05 Plunging Fire), Stealth (24.33, left out of
   M88 by the user's choice; since M103 the Genestealers no longer list it: the fetch tool evaluates BSData's
   Chameleonic condition, D-105), and a terrain editor for custom battles. Left open from M89: charge odds round walls (D-090's
   open list). M91 built the army plan's terrain rates and holding fire to stay hidden, both
   off by default (no measured gain, D-092); the 55% head-to-head target is open.
2. **Objectives** (14) and a simple mission: the engine is done in M86 (D-084), the bot in M87 (D-086). This enables
   Bolter Discipline. Left open from M86: nothing secures an objective yet (14.03 is state only). Left open from
   M87: the objective scenario's balance (the Chaos Space Marines win about a third: the Tyranids' OC takes the
   Centre; an asymmetric mission, other armies or terrain are the levers) and units holding back (about as at M83).
   M90 adds Objective Consolidation (12.08). M91 built the objective terms into charges, pile-ins and consolidations
   (off by default: no measured gain, D-092).
   - **Bot personalities** (after M87): Aggressive (values kills and charges, takes risks) and Tactical (values
     objectives, holds home, trades carefully), as weight presets on the one bot.
3. **Unit-specific abilities** for the two V1 units (Bolter Discipline, Tactical Mainstay, Skulking Horrors, Synapse).
4. **Core stratagems** (15): M95 (D-096) built reaction windows, CP spending (15.01), Command Re-roll and Insane Bravery;
   M96 (D-097) Fire Overwatch with Snap Shooting, Heroic Intervention and Counteroffensive; M97 (D-099) Explosives and
   Crushing Impact. Still to do: Epic Challenge ([PRECISION], attached units), Rapid Ingress (reserves) and Smokescreen
   (a SMOKE unit).
5. **More unit types** (M59–M70 added the fetch-tool fixes, Hazardous, Sustained Hits, Extra Attacks, Twin-linked,
   Random Characteristics, 17.01/17.03 and oval bases). Still to do:
   - **Weapon abilities:** Lethal Hits (24.23), Devastating Wounds (24.10), Anti-X (24.03), Melta (24.25), Lance
     (24.21), Precision (24.28). Until then, weapons with them are refused when selected (D-071).
   - **Fetch tool:** "Hunter: Monster/Vehicle" profiles (refused today), wargear limits ("1 in 5", "1 per unit"),
     `modifiers`/`hidden`, and bases with no size ("Hull", "-").
   - **Unit-level core abilities:** Feel No Pain (24.12), Deadly Demise (24.08), Leader and attached units (19),
     FRAME (17.02); unit abilities stay out of scope until item 3.
   - **Candidate units:** Assault/Heavy Intercessors, Infernus, Bladeguard, Hellblasters; Hormagaunts, Neurogaunts,
     Tyranid Warriors.
   - **Open items carried from M59–M70** (each where it was left):
     - *Bots, teamwork:* done in M78–M83 (D-083): an army plan forms groups of two or three units on one target;
       Normal moves its groups together, focuses fire, finishes wounded units and charges jointly; a unit without a
       group closes in unless outreached. Left open (M83's Results): the rosters' Tyranid gang-ups (1.7x, not 2x), lone
       engagements and units never within 12" (not halved: the Tyranid infantry is outreached and still holds back
       40-50" away), Normal's rosters p95 (16 ms) on this machine, and the plan's stability (about 60% of an earlier
       mover's partners are still partners when they move, M80). M87 takes over the gang-up, lone-engagement and
       holding-back items (with objectives). (M85, D-085: the Hard and `normal-m77` items went with them.)
     - *Bots:* they never turn an oval (M66, M68, M69); random damage is planned at the preview's maximum (M62, M68);
       the Desperate Escape guard checks one to three failed hazard rolls (M68, M69); the firer's own hazard loss is
       priced in the choice of profile but not taken off Normal's move score, and D-071's "no hazard roll after the
       last enemy model is destroyed" is ignored there (M68); Normal's two-half-turn horizon keeps far units holding
       (M68: measured right for these armies).
     - *Client:* the per-model editors choose one declaration per model, and the Split popup splits only the main
       weapon (M60); no setting re-rolls [TWIN-LINKED] automatically (M61); at a narrow window the action bar can
       still clip a long casualty hint or the "Damage left to allocate" box (scroll the bar; M70).
     - *Engine:* the oval-against-oval turn check is conservative (M65; the rosters have one oval).
     - *Fetch tool / datasheets:* a mixed ranged/melee weapon's profiles list under the first profile's type (M59).
       The ability-name modifiers (Deadly Demise X, Scouts X) and hidden-ability conditions are evaluated since M103
       (D-105).
   - **Open items carried from M71–M77** (custom battles; each where it was left):
     - *Bots, random armies:* the rates of `kMaxLoadouts` and `kMaxAdvanceSteps` were measured at M73 and not
       re-instrumented since. (M85, D-085: Hard's items there went with Hard.)
     - *Bots, deployment:* the bot never turns an oval when setting it up, and its candidates are whole-inch
       translations of core's proposal (M77, D-081).
     - *Client, hand deployment:* no snapping or "Fix illegal moves" for a set-up (a refused ghost stays where it was let
       go, D-082 part 2, M76); at 1280x800 one long unit name in the builder ("Chaos Terminator Squad 3") is clipped
       before its number (M75).
     - *Manual checks by mouse on Windows* (for the user, M76, M77): build, save and reload two lists; deploy by hand
       against the bot (dragging, Shift-dragging, turning the Tyrannofex with Q / E and Shift+wheel, Enter, Undo);
       finish a custom battle.
     - *Factions:* custom battles offer Chaos Space Marines and Tyranids only, at Incursion (1000 points); Space Marines
       stay for the old scenarios (agreed scope).
6. **Networking:** a server-authoritative host runs the engine, clients send `GameAction`s and receive events or snapshots, and spectators subscribe to events. The engine API shouldn't need to change. If it does, that's a bug in the earlier design.
7. **Attached units, transports, reserves, aircraft** (17–23).
