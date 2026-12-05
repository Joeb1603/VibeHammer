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

V1 (M0–M13) and the post-V1 milestones M14–M133 are done; Phase 1 of the roadmap ended with M117, and M118 began Phase 2. Their full text
(prompts, acceptance checks, results and open items) is in `docs/plan_archive.md`, with the Phase 1 batch list; read a section there only when the current milestone needs it. Still open from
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
| M106 | Scouts and the scout move, Infiltrators (open items) |
| M107 | Leader, Support and attached units (open items) |
| M108 | Actions (open items) |
| M109 | Secured objectives (open items) |
| M110 | Strategic reserves (open items) |
| M111 | Transports with Firing Deck (open items) |
| M112 | Epic Challenge and Smokescreen, the last core stratagems (open items) |
| M113 | Flying and surging in 2D, and Hover (open items) |
| M114 | Aircraft (open items) |
| M115 | FRAME and Super-Heavy Walker (open items) |
| M116 | Strike Force (open items) |
| M117 | The coverage check (open items) |
| M118 | Battlefield roles and the mission file (open items) |
| M119 | Mission state and turn history (open items) |
| M120 | Mission actions (open items) |
| M121 | The scoring language (open items) |
| M122 | Card rules beyond scoring (open items) |
| M123 | The Take and Hold and Purge the Foe decks (open items) |
| M124 | The Reconnaissance and Priority Assets decks (open items) |
| M125 | The Disruption deck (open items) |
| M126 | Force disposition, the matrix and the mission sequence (open items) |
| M127 | Secondary missions, the engine (open items) |
| M128 | The 18 secondary cards (open items) |
| M129 | The terrain editor, with terrain objectives of any convex shape (open items) |
| M130 | Layouts 1-15, the Take and Hold matchups (open items) |
| M131 | Layouts 16-30, Purge the Foe's matchups and Reconnaissance's mirror (open items) |
| M132 | Layouts 31-45, the Priority Assets and Disruption matchups: all 45 in (open items) |
| M133 | The client for missions (open items) |

---

## Phase 2 of the roadmap: the batch (M118 onwards)

The roadmap's Phase 2 (`docs/roadmap.md`) makes a mission **data** read by one scoring engine: the 25 primary and 18
secondary cards of the mission pack (`docs/gdmissions/missions/`), the force disposition matrix
(`docs/gdmissions/force_disposition.md`), the Tournament Companion's sequence (`docs/gdmissions/tournament_companion.md`)
and the 45 layouts (`docs/gdmissions/layouts.md`) become files, not code, and the bot reads the same data. Planned with
the user on 2026-12-03.

**The user's answers (2026-12-03).**
- **Batch mode: like Phase 1.** Each milestone is started without asking. A rule the text leaves open is decided
  conservatively and recorded in that milestone's decision file under "own decision" for the user's review. Everything
  else in `CLAUDE.md` holds: the rules text is read first, nothing is implemented from memory, every rule and card has
  tests, no test is skipped, deleted or weakened, and each milestone ends green, committed and merged.
- **Territory and No Man's Land** (the cards use both; neither `docs/rules/` nor `docs/gdmissions/` defines them):
  working assumptions, recorded as own decisions in M118's decision file. A player's territory is the side of the
  layout's dashed line that holds their deployment zone; No Man's Land is everything outside both deployment zones.
- **Event rules, for mission-pack games only** (the house mission, D-084, and every older scenario keep their rules):
  all five battle rounds are played out even when an army is wiped out (the Companion's step 13; D-007's instant win
  does not apply); the force disposition is a free choice until Phase 3's detachments limit it; equal VP is a draw (no
  points tiebreak); no Battle Ready 10 VP.
- **Layouts:** a terrain editor that draws the layout's reference image under the board comes first (the images give a
  rotated baseplate's corner and offset, not its angle); three milestones then transcribe 15 layouts each.
- **Secret secondary choices:** the engine reveals both players' choices together; the client hides the first choice
  until both have chosen, and the bot's choice never reads the opponent's pending choice. Tactical cards are drawn from
  the seeded dice at draw time, so no deck order is stored for anyone to read.
- **Scope:** the engine, then a client milestone and a bot milestone, so that a whole mission-pack game can be played
  against the bot.
- **Open: the repo's visibility.** It is public (checked 2026-12-03) while `docs/rules/`, `docs/gdmissions/`,
  `docs/wahapedia/` and `docs/datasheets/` are tracked; the user decides later.

**Own decisions made while planning** (M118's decision file lists them for review):
- a home objective is the one in that player's deployment zone (the layouts' red and blue home icons);
- operation markers have no position: each is attached to an objective or a terrain area, which is all any card reads;
- a terrain area "within" a zone or territory means any part of it is (D-009's within); "wholly within", all of it;
- the Defender deploys first in mission-pack games (the Companion's step 8); D-081's order stays for the others.

**What the cards need** (read from every card; each milestone's section gives the detail):
- *battlefield roles:* Attacker and Defender edges (a layout's top edge is the Attacker's), each layout's deployment
  zones from a named deployment ("Tipping Point" is stepped rectangles, "Search and Destroy" quarters with a circle cut
  out), the territory line, No Man's Land, table quarters, the centre of the battlefield, and objectives typed home (one
  per side), central and expansion: in the layouts every one is a terrain objective (14.01), with 14.01.01's 40 mm
  marker kept for points off terrain;
- *mission state:* operation markers per player, and tags with an owner and a lifetime on objectives (cleansed,
  consecrated, triangulated, decoyed), terrain areas (trapped, plundered) and units (condemned, surveilled, consecration,
  beacon, guarding, tempting target);
- *mission actions:* the 12 cards' actions (Cleanse, Plunder, Extract Intelligence, Triangulate, Surveil the Foe,
  Sensor Sweep, Sabotage, Secure Asset, Vanguard Operation, Maintain Control, Booby Trap, Decoy) on top of 16 (M108);
- *turn history:* units destroyed this turn and the previous one (by which unit, and where they started), units that
  left the battlefield (the Companion: destroyed, embarked or removed), control at the start of the turn, actions
  completed, starting strength, CHARACTER and W 10+ models destroyed;
- *scoring rows:* battle rounds (first, first and second, second onwards, second to fourth, fifth, any, end of battle),
  a trigger (end of your turn; end of your Command phase or the end of your turn in the fifth round; end of a turn; end
  of your opponent's turn or the fifth round), a condition, VP, and how rows combine (`or`, `cumulative`, per unit,
  "+N", a card's cap);
- *card rules beyond scoring:* start-of-turn selections (Punishment), "each time" triggers (Consecrate, Surveil the
  Foe), start-of-battle placements (Locate and Deny), the secondaries' WHEN DRAWN rules and Burden of Trust's;
- *the Companion's sequence:* dispositions and the matrix, the layout, the Attacker/Defender roll-off, secret Fixed or
  Tactical secondaries, battle formations, deployment (Defender first, a TITANIC unit skips its player's next set-up),
  redeployment (Attacker first), the first-turn roll-off, pre-battle rules, five rounds, the caps (primary 45 VP and
  15 a round; secondaries 45 VP, 15 a round and 20 per Fixed card), and the result.

**The batch, in order.** One milestone per session (`/clear` between them, unless the user asks for several in one).
Each gets its full section here (scope, rules, design, acceptance) when it starts, a decision file (D-120 onwards),
tests named after its rules or, for a card, `MC_<Card>_...` citing the card, a replay, the full `ctest` and the arena's
identity set (`docs/dev/bot_arena.md`), then a PR merged into `main`. The house mission (D-084) stays byte for byte:
its scenarios, saves and replays load and play as now.
1. **M118: battlefield roles and the mission file** (xhigh). Mission files (`data/missions/`, new) and deployment maps
   (`data/deployments/`, new): Attacker and Defender edges, zones as polygons with circle cut-outs (today a zone is a
   full-width strip, `DeploymentZone`), the territory line, No Man's Land, table quarters, the centre; objectives typed
   home (a side), central or expansion, each a terrain objective or a 40 mm marker; sides A and B mapped to Attacker
   and Defender; the queries, with D-009. D-084 re-expressed as `data/missions/house_d084.json` (the old inline block
   still loads). The client draws the zones, the territory line and the objective icons.
2. **M119: mission state and turn history** (high). One tag store (subject, owner, name, lifetime) and operation
   markers attached to objectives or terrain areas; the turn-history record behind the queries above; round trips.
3. **M120: mission actions** (high). The cards' STARTS, UNITS, USE LIMIT ("a different objective each"), COMPLETES,
   RESTRICTIONS and effects on top of M108's `ActionDefinition`; the 12 card actions tested as fixtures.
4. **M121: the scoring language** (xhigh). A row: rounds, trigger, a condition from a fixed query vocabulary, VP,
   combination and caps; evaluated where 07.02 and 07.03 put mission rules (after the other rules triggered there);
   `VictoryPointsScored` per card and row. D-084 re-expressed in it and scoring identically.
5. **M122: card rules beyond scoring** (high). Start-of-turn selections, "each time" triggers, end-of-turn and
   start-of-battle placements, as player decisions.
6. **M123: the Take and Hold and Purge the Foe decks** (high). Ten primary cards, each row tested in a scripted game.
7. **M124: the Reconnaissance and Priority Assets decks** (high). Ten cards, with their actions.
8. **M125: the Disruption deck** (high). Five cards: every primary is in.
9. **M126: force disposition, the matrix and the mission sequence** (xhigh). A free disposition each and each side's
   own primary from the matrix; the layout; the Attacker/Defender roll-off and choice; Defender first with the TITANIC
   skip; the redeploy step; the first-turn roll-off; five rounds played out; the caps; most VP wins, equal VP a draw.
   New stages; saves and replays go to format 8.
10. **M127: secondary missions, the engine** (xhigh). Fixed or Tactical chosen secretly and revealed together, two
    Fixed cards; Tactical cards drawn at draw time, two at the start of your Command phase; WHEN DRAWN; the
    once-per-battle 1 CP swap; achieving at the end of each turn (the turn's player first); discarding for 1 CP; the
    caps.
11. **M128: the 18 secondary cards** (high). Each tested, its Fixed and Tactical rows separately.
12. **M129: the terrain editor** (medium, client). Terrain areas (rotated polygons), features (ruin walls, obstacles),
    objectives and zones, drawn over a layout's reference image and saved as a layout file.
13. **M130, M131, M132: the 45 layouts** (medium; 15 each, by matchup). Each placed in the editor over its image; a
    test that every file loads, that each objective is a terrain area of its type and that the zones match the
    deployment map; a screenshot of each compared by eye.
14. **M133: the client for missions** (high). The disposition and layout pickers, both primaries and a VP tracker per
    card, the secondaries (the hidden choice, the hand, drawing and discarding), markers and tags on the board, the
    actions' prompts.
15. **M134: the bot for missions** (xhigh). Every new decision answered legally; VP valued from the mission data
    through a read-only scoring forecast (roadmap Phase 5, item 1), in place of D-086's terms in mission-pack games; the
    arena over the matrix; docs, and Phase 2's "Done when" checked.

**Done when** (the roadmap): any pairing of dispositions, on any of its three layouts, can be set up and scored to the
end, and each card's scoring is covered by tests with scripted games.

The order may change when a milestone finds a dependency; say so in the milestone's section. Open for the user: the
repo's visibility, and each decision file's "own decision" marks.

**Single-session run, 2026-12-04.** The user's ruling of 2026-12-04: M120-M134 are done back to back in one session.
`CLAUDE.md`'s "one milestone per session, `/clear` between them" is waived for this run; a milestone is finished,
committed (one commit each, named after it and its rules) and pushed before the next starts, and context compaction
stands in for `/clear` (after a summary, re-read this list and the current section). Per milestone the touched targets
are built and its own tests and the replay tests run; the full build, the full `ctest` and the identity set run once at
the end, then one PR for the run, rebase-merged. Progress (ticked with the milestone's commit):
- [x] M120 mission actions (D-122)
- [x] M121 the scoring language (D-123)
- [x] M122 card rules beyond scoring (D-124)
- [x] M123 Take and Hold, Purge the Foe (D-125)
- [x] M124 Reconnaissance, Priority Assets (D-126)
- [x] M125 Disruption (D-127)
- [x] M126 force disposition, the matrix, the mission sequence (D-128; format 8)
- [x] M127 secondary missions, the engine (D-129)
- [x] M128 the 18 secondary cards (D-130)
- [x] M129 the terrain editor, with polygon terrain objectives (D-131)
- [x] M130 layouts 1-15, the Take and Hold matchups (D-132)
- [x] M131 layouts 16-30, Purge the Foe's matchups and Reconnaissance's mirror (D-133)
- [x] M132 layouts 31-45, the Priority Assets and Disruption matchups: all 45 in (D-134)
- [x] M133 the client for missions (D-135)
- [x] M134 the bot for missions (D-136)
- [x] the end: full build, full `ctest`, `git diff tests/replays` new files only, the identity set, the PR merged
  (2026-12-05: the full Debug build clean; the full `ctest` found five checks the run had outgrown, fixed in their
  milestones' follow-up commits (D076's and D074's old-file lists, D-081's message, D-024's client allowlist, D095's
  stratagem count), then all 2,719 tests passed (the 93 disabled generators and searches not run); `tests/replays/` 12 new files, none changed; the identity set, 13 runs of 200
  games at the defaults, all 2,600 identical to the M119 binary in every field and clean; the matrix 75 of 75 clean.)

---

## M134: the bot for missions (D-136)

**Effort:** xhigh (a read-only scoring forecast in core, the bot's objective values read from it in mission-pack games,
the arena over the matrix, measured; Phase 2's "Done when").
**Plan mode:** no (the batch above; the single-session run of 2026-12-04).
**Scope:** the batch's fifteenth item: the bot plays a mission-pack game for its cards. Every new decision (M126-M128:
the roll-offs, the Attacker, the secondary choice, the draws, WHEN DRAWN, achieving and discarding, the card rules'
selections) answered legally, as before (the first listed answer, D-128-D-130); the objectives valued by the VP the
side's own cards and the opponent's would give for controlling each, read through a read-only forecast of the
mission's scoring (roadmap Phase 5, item 1) in place of D-086's per-objective VP, in mission-pack games only; the
arena over the matrix (every pairing of dispositions on each of its layouts); Phase 2's "Done when" checked. Not here
(roadmap Phase 5, items 3-4): mission actions (the bot still starts none, M108) and playing the secondaries (which
cards to keep, play for or discard).

**Rules:** 14.02 (control), 14.02.01 (control determined on entering a phase's end), the Tournament Companion's steps
6 and 14 (`docs/gdmissions/tournament_companion.md`), the cards' scoring (D-123-D-130). Decisions: D-054 (the bot is a
player), D-086 (the objective terms), D-092, D-128-D-130, D-136 (this one).

**Design** (D-136 has the details)
- *Core (read-only):* `core/rules/scoring_forecast.hpp`: `ScoringPoint` (a moment, the turn's player, the battle
  round), `scorings_after_turn(state, turn_side, round)` (the scorings that read control as that turn ends: its End of
  Turn step, the next player's Command phase, and at the end of the last battle round its end and the battle's),
  `forecast_vp(state, side, points)` (the VP the side's active cards would score at those points were the battlefield
  as it is: each due block's rows, `evaluate_block`, up to the block's cap) and `objective_values(state, side, points)`
  (per objective, `forecast_vp` with the side controlling it less with nobody controlling it, the others as they
  are; one scratch copy). `block_due` gains an overload with the battle round.
- *Bot:* `src/ai/normal/mission_values.hpp`: in a mission-pack game, what an objective is worth per scoring (the
  larger of its values after this turn and after the next) for the army plan's area sets, the move score's approach
  and the shooting at holders, and the timed values for the objective terms (`objective_outlook`, `fight_outlook`):
  our cards' VP as this turn ends (a new term, `ours_now`: our level against theirs at the end of our turn), theirs
  then (denied), and ours as their next turn ends plus theirs then (held through their turn). D-086's terms elsewhere
  unchanged. One VP is worth 25 points in a mission-pack game (D-084's rate). A key, `mission_forecast` (0 or 1): at 0
  a mission-pack game plays as at M133; the default by measurement.
- *Arena:* `--mission-pack <a>,<b>[,<layout 1-3>]` (a custom battle of the stock lists or `--army-a` / `--army-b` on
  the pack, `--battle-size` as before) and `--matrix 1` (game n on the n-th of the matrix's 75 pairings and layouts, in
  turn).
- *Own decisions:* see D-136.

**Acceptance**
- [x] **Forecast:** `scorings_after_turn` for each turn of a battle round and the last; `forecast_vp` equals what the
  engine then scores for a scripted position on several cards; `objective_values` (`D136_Forecast`).
- [x] **Bot:** the area values in a mission-pack game come from the cards, the house mission's are unchanged; whole
  mission-pack games of bots finish with every action accepted (`M134_Bots`).
- [x] **Arena over the matrix:** `--matrix 1` over all 75 pairings and layouts, every game finished and clean; the key
  measured (with it against without it, both sides each way).
- [x] **Identity set:** unchanged (no mission-pack game in it): at the end of the run, with the full `ctest`.
- [x] **Phase 2's "Done when":** any pairing on any of its layouts set up and scored to the end (the matrix run), each
  card's scoring covered by tests (`MC_*`); recorded in `docs/roadmap.md`.

**Results** (D-136 has the details)
- Core: `core/rules/scoring_forecast.hpp` (`scorings_after_turn`, `forecast_vp`, `objective_values`), `block_due` with
  a battle round; `D136_Forecast`, 6 tests.
- Bot: `normal/mission_values.hpp` read by the objective terms (the new `ours_now` term), the army plan, the approach and
  the shooting; one VP worth 25 points on the pack; the key `mission_forecast`, default 1. A fix found in the first
  matrix game: the bot's state hash now reads the cards and the secondary hands (only when the mission has them), since
  two cards achieved at one turn's end tripped D-054's loop guard. `M134_Values`, `M134_Arena`, `M134_Bots`,
  `M134_Hash`, `M134_Replay`: 10 tests; the replay `m134_mission_pack_bot_game.json` (a whole bot game on the pack from
  the test-only fixture `tests/data/scenarios/m134_mission_pack.json`, seed 134, 893 steps).
- Arena (Release): `--matrix 1 --games 75` at the defaults, 75 of 75 finished at the end of battle round 5, no
  rejection, revert or fallback (p95 26.1 ms, max 0.84 s a decision). The key head to head, 150 games each way over the
  matrix: the side with it won 202, the side without 96, 2 draws (+106 in 300); better on every family by the key side's
  disposition (Take and Hold 44-16, Purge the Foe 42-18, Reconnaissance 44-16, Priority Assets 40-20, Disruption 32-26).
- Phase 2's "Done when": met (D-136 section 4; `docs/roadmap.md`).
- The identity set and the full `ctest`: at the end of the run (below): all 2,600 games identical to the M119 binary,
  all clean; the full `ctest` green.

**Open items**
- For the user: D-136's own decisions; the bot's mission actions and secondaries (roadmap Phase 5, items 3-4).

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
   - **Unit-level core abilities:** Feel No Pain (24.12), Deadly Demise (24.08) and Leader with attached units (19) are
     done (M104, M107); FRAME (17.02) is M115; unit abilities stay out of scope until item 3.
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
7. **Attached units, transports, reserves, aircraft** (17–23). Attached units: done in M107 (D-109).
