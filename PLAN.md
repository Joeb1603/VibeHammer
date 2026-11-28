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

V1 (M0–M13) and the post-V1 milestones M14–M104 are done. Their full text (prompts, acceptance checks, results and open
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
M104 (D-106): Feel No Pain and Deadly Demise; M105 (D-107): Stealth, Lone Operative and Fights First. Still to do, one milestone per session (`/clear` between them). Each gets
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
5. **M106: Scouts and the Scout move (24.31, 24.32) and Infiltrators (24.20):** the Resolve Pre-battle Abilities step
   after deployment (D-081), for the engine, the client's hand set-up and the bot.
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
M99 to M105: the M77 deployment bound (M99's open items) and each decision file's "own decision" marks.

---

## M105: Stealth (24.33), Lone Operative (24.24) and Fights First as a datasheet ability (24.13, 12.04) (D-107) ✅ (done; the manual mouse checks open)

**Effort:** high (three abilities across visibility, targeting, cover and the fight sequence; no new step).
**Plan mode:** no (the batch above).
**Scope:** three more unit core abilities applied (D-105 made them data): Stealth's benefit of cover against every
ranged attack; Lone Operative's limits on visibility and on [INDIRECT FIRE] targets (24.19, D-103), with the app's
24.24.01 (the highest X) and 02.02.01 (9" to 30"); Fights First from a datasheet in 12.04's Resolve Fights First Combats
step with a charger's (11.04) and Counteroffensive's (15.12). Not here: "unless part of an attached unit" (no attached
units until M107: `TODO(M107)`). Our datasheets have none of the three (the Genestealers' Stealth is hidden without
Chameleonic, D-105), so they are tested on stand-ins.

**Rules:** 24.33, 24.24 (and the app's 24.24.01), 24.13, 12.04, 11.04, 13.08 Benefit of Cover, 13.09 Hidden, 06.01
Visibility, 24.19 / 10.07 Indirect Shooting, 24.18 [IGNORES COVER] (names Stealth), 24.29 [PSYCHIC], the app's 02.02.01
Other Modified Rules, FAQ Q73. Decisions: D-009, D-020, D-024, D-087-D-089, D-091, D-093, D-097, D-103, D-105, D-106,
D-107.

**Design** (D-107 has the full text)
- *Stealth:* `has_stealth` (abilities are per unit, D-105). `make_weapon_selections` records the benefit of cover for
  every ranged attack at the unit (any shooting type, terrain or not), unless [IGNORES COVER] or [PSYCHIC]; the BS is
  worsened by 1 once, whatever else gives cover (D-089).
- *Lone Operative:* `lone_operative_mm` (the highest X, bounded to 9"-30"; own decision: the app's bound applies to the
  X too) and `beyond_lone_operative` (an enemy observer more than X" from every model of the unit, D-009). Applied first
  in every visibility query (`model_visible`, `unit_visible_to_model`, `model_visible_to_model`, the shooting rules'
  cache), so targets, Explosives, [PRECISION] and 10.07's spotter all see it; `visibility_problem` gains the kind
  `LoneOperative`. An [INDIRECT FIRE] profile can't target it from beyond X" in any shooting type (24.24's own reason).
  Each model is judged where it stands; models of the unit's own side are never kept away.
- *Fights First:* `has_fights_first`, read by `is_fights_first_unit`: the unit is selected in Resolve Fights First
  Combats with the chargers, alternating from the turn player (D-020 unchanged). Engaged from an earlier turn, the other
  player's Fights First unit now fights before the turn player's units.
- *Unreadable instances:* refused at load (`build_game_state`, 24.13 / 24.24 / 24.33, as D-106), reported in play
  (`UnreadableAbility`) when the unit is shot at or the Fight step begins.
- *Saves and replays:* no format bump (nothing is a step; an older file with none of the three plays as before). The
  one replay whose state has one of them (m59: the Genestealers' pre-M103 "Stealth") was regenerated with its
  generator: the same steps, only the embedded ability names change.
- *Bots:* the hypothetical volleys see both through core's queries (`unit_ranged_volley`: Stealth's cover, no volley
  beyond a Lone Operative's X); the fight exchanges of the charge planning and the move score take 12.04's order for a
  datasheet Fights First unit (`analysis::other_fights_first`). Rules knowledge, always on: no datasheet has them, so
  nothing to measure behind a key.
- *Client:* the three abilities' help marked as in the game; the cover line names Stealth ("Benefit of cover
  (Stealth): BS 3+ worsened to 4+ (24.33, 13.08)") with Stealth's help in the shot menu; the shot editor's refusal is
  core's 24.24 reason. `core/rules/core_abilities.hpp` joins the client's allowed read-only rule headers (D-024).

**Acceptance**
- [x] **Stealth:** cover without terrain, the worsened BS rolled, not against [IGNORES COVER] or [PSYCHIC], one benefit
  with terrain or [INDIRECT FIRE], unreadable reported and refused. `R24_33_Stealth`.
- [x] **Lone Operative:** not visible beyond 12", per model, X" and the highest instance, 9"-30", friendly models not
  kept away, the visibility problem's kind, [INDIRECT FIRE] in Indirect and Normal shooting, unreadable reported and
  refused. `R24_24_LoneOperative`.
- [x] **Fights First:** the datasheet ability makes a Fights First unit, the other player's unit fights first, a
  charger's and a datasheet's share the step from the turn player, only Fights First units in that step, unreadable
  reported and refused. `R24_13_FightsFirst`, `R12_04_Fight`.
- [x] **Serialization:** nothing new is written; the abilities round trip as names. `D107_Serialization`.
- [x] **Client:** `M105_*` client tests; M103's help test updated (the three abilities are in the game now).
- [x] **Bots:** `M105_*` ai tests (the volleys, the fight order, clean games with all three).
- [x] **Replay:** `m105_stealth_fights_first.json` (`D107_Replay`); m59 regenerated on purpose.
- [x] **Identity set:** all thirteen arena runs identical to the M104 binary.
- [x] **Full `ctest`** green.

**Results** (D-107 part 6 has them)
- *Rules and client:* `R24_33_Stealth` (5 tests), `R24_24_LoneOperative` (9), `R24_13_FightsFirst` (2),
  `R12_04_Fight` (3), `D107_*`; `M105_*` (3 client tests, 4 bot tests).
- *The replays:* new `m105_stealth_fights_first.json` (seed 555, 87 steps: Stealth's cover in Normal and close-quarters
  shooting, a charger's and a datasheet's Fights First in one step, then the Termagants fighting first in round 2).
  `m59_rosters_fixture_round1.json` regenerated on purpose: its pre-M103 state gave the Genestealers Stealth; now the
  same steps and expectation, only the embedded ability names changed. Every other replay byte for byte; format 5.
- *The bots:* all thirteen arena runs identical to the M104 binary in every field (2,600 of 2,600 games), all clean;
  the bot pins stand.
- *Tests:* The full `ctest` passes, 1,901 of 1,901 (Linux, Ninja/GCC).

**Open items.**
- **For the user:** D-107's own decisions (app 02.02.01's bound applied to the X; Lone Operative refusing [INDIRECT
  FIRE] in every shooting type; the reports of unreadable instances; no format bump; m59 regenerated, the M68 state
  fixture kept).
- "Unless part of an attached unit" and the rest of the app's 24.24.01 come with attached units (M107).
- The bot's other exchanges (the army plan's shooting aims, the defensive reply) assume the turn player fights first
  unless a unit charged, as before; only the charge planning and the move score take a datasheet Fights First unit.
- The manual checks by mouse on Windows, as before: here the Stealth cover line and the Lone Operative refusal in the
  shot menu.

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
