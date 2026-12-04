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

V1 (M0–M13) and the post-V1 milestones M14–M117 are done; Phase 1 of the roadmap ended with M117. Their full text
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

---

## M118: battlefield roles and the mission file (D-120) ✅ (done; the manual mouse checks open)

**Effort:** xhigh (zones of any shape read by every set-up rule, a mission file format, the queries the cards need, and
every older scenario, save and replay byte for byte).
**Plan mode:** no (the batch above).
**Scope:** the batch's first item. A mission's battlefield becomes data:
- **Deployment maps** (`data/deployments/`, new): the six deployments of the 45 layouts, measured from
  `docs/gdmissions/layouts/*.png` (votes over every image of a deployment, 1/4" cells; x west to east 0-44", y south to
  north 0-60", north is the layouts' top edge, the Attacker's):

  | Deployment (layouts) | Attacker zone | Defender zone | Territory line |
  |---|---|---|---|
  | Tipping Point (10) | north: (0,48)-(44,60) + (0,40)-(22,48) | south: (0,0)-(44,12) + (22,12)-(44,20) | (0,26)-(44,34) |
  | Search and Destroy (8) | north-west quarter minus a circle at (22,30), 9" radius | south-east quarter minus it | (0,0)-(44,60) |
  | Crucible of Battle (7) | triangle (0,30),(44,60),(0,60) | triangle (0,0),(44,0),(44,30) | (0,15)-(44,45) |
  | Hammer and Anvil (5) | north 18" | south 18" | y = 30 |
  | Dawn of War (6) | west 12" | east 12" | x = 22 |
  | Sweeping Engagement (9) | west: (0,0)-(8,30) + (0,30)-(14,60) | east: (30,0)-(44,30) + (36,30)-(44,60) | (19,0)-(25,60) |

  A zone is convex polygons (their union) minus circle cut-outs; each map names the Attacker's and Defender's edges and
  the territory line (the layouts' dashed line).
- **A scenario on a map:** `"deployment_map"` (a repo-relative path) and `"attacker": "A"|"B"`; the sides give no
  `deployment_zone`; hand deployment only (`"deployment": "alternating"`, D-081).
- **Mission files** (`data/missions/`, new): D-084's block with a name and each objective typed `home`, `central` or
  `expansion`; `data/missions/house_d084.json` is the objective scenario's block exactly, with kinds and a name. A
  scenario's `"mission"` may name a file; the inline block still loads; the arena's `--mission` and the army builder
  read either.
- **The queries** (D-009 throughout): Attacker and Defender and their edges; each side's zone (legacy strip or map
  region); territories; No Man's Land; table quarters; the centre; within X" of the centre or an edge; units, models,
  terrain areas and objectives within or wholly within each region; the home objective of each side, central and
  expansion objectives.
- **Set-up on a map:** 03.02's "wholly within", 24.32 Scouts, 24.20 Infiltrators and 20.04's ingress read the map's
  zones; `propose_set_up` scans the zone in its own frame. D-081's order is kept (M126 brings the Defender-first rule).
- **Client:** the zones, the cut-outs, the dashed territory line, the objective icons by kind and the Attacker/Defender
  labels; a map's deployment by hand. **Bot:** deploys at the proposal on a map (mission play is M134).
- **Byte for byte:** every shipped scenario keeps its inline blocks; new fields are omitted at their defaults; the bot's
  state hash ignores the static map data. No format bump.
Not here: scoring rows (M121), mission state (M119), the mission sequence and Defender-first deployment (M126), layouts
with terrain (M129-M132).

**Rules:** 01.04, 03.02, 14.01, 14.02, 20.04, 24.20, 24.32; the Tournament Companion's steps 4, 5 and 8 and the cards'
phrases (`docs/gdmissions/`). Decisions: D-009, D-081, D-084, D-087, D-094, D-111.

**Design** (D-120 has the full text)
- *Geometry:* `core/geometry/region.{hpp,cpp}`: convex differences; a region's inside pieces (parts minus each cut-out
  as a circumscribed polygon within EPS_MM/2) and outside pieces (the battlefield minus the parts, plus each exact
  circle); within, wholly within (exact) and distance for bases and shapes.
- *State:* `core/state/deployment_map.{hpp,cpp}` (`DeploymentMap`, its derived geometry shared and ignored by `==` and
  JSON); `GameState::deployment_map` and `attacker`; `SideInfo::deployment_zone` optional; `ObjectiveArea::kind`;
  `Mission::name`.
- *Queries:* `core/state/battlefield_roles.{hpp,cpp}` (`zone_of` with the legacy branch calling the old code exactly).
- *Data:* the loader's `"deployment_map"`, `"attacker"` and `"mission"` path; `load_mission_block` reads a mission file too.
- *Client:* `logic/battlefield_view.{hpp,cpp}`; the board and the Game panel. *Bot:* `deploy_policy`.

**Acceptance**
- [x] **Maps:** the six files load; sample points match the table; zones are on their edge, apart and within their own
  territory; bad files are refused. `D120_DeploymentMaps`.
- [x] **Regions:** convex differences; within, wholly within and distance for round and oval bases at an L's corner and
  the cut-out, against brute force. `D120_Region`.
- [x] **Roles and regions:** Attacker/Defender, edges, territories, No Man's Land, quarters, the centre, units and areas
  within each (D-009). `D120_Roles`, `D009_WithinWhollyWithin`.
- [x] **Objectives:** kinds load and round trip; home objectives per side; refusals. `D120_Objectives`.
- [x] **The mission file:** `house_d084.json` equals the objective scenario's block with kinds and a name, and plays
  the same games. `D120_Mission`.
- [x] **Serialization:** the map, the attacker, kinds and name round trip; old files byte for byte. `D120_Json`.
- [x] **Set-up on a map:** proposals validate for both rosters on every map; the cut-out and the corners refuse and
  accept as drawn; Scouts, Infiltrators and ingress read the map. `R03_02_SetUp`, `R24_32_Scouts`,
  `R24_20_Infiltrators`, `R20_04_Ingress`.
- [x] **Bots:** deploy and play a whole game on a map; the state hash ignores the static data. `M118_Bots`.
- [x] **Client:** zone fills, the line, the marks, hand deployment on a map, a save round trip. `M118_*`.
- [x] **Replay:** `m118_search_and_destroy.json` (`D120_Replay`).
- [x] **Identity set:** every run identical to the M117 binary in every field.
- [x] **Full `ctest`** green.

**Results** (D-120 parts 2-7 have the details)
- Six deployment maps (`data/deployments/`), measured from the layouts' images; `data/missions/house_d084.json` is the
  objective scenario's block with kinds and a name (`D120_Mission` pins it); two fixtures on Search and Destroy and Dawn
  of War with the rosters' armies (`tests/data/scenarios/m118_*`) and a test mission file.
- Rules: `tests/m118_battlefield_roles_test.cpp`, 35 tests (and the replay's generator and a timing report:
  `legal_actions` at a map's first Deploy decision takes at most 30 ms in a Debug build, Crucible of Battle's triangles).
  Client: 7 `M118_*` tests. Bot: 3 `M118_Bots` tests.
- Saves and replays: no format bump; no existing file changed (every shipped scenario keeps its inline blocks); new
  `m118_search_and_destroy.json` (format 7, seed 118).
- The identity set: all thirteen runs identical to the M117 binary in every field (2,600 of 2,600 games, all clean).
  The map fixtures in the Release arena: 50 games each on Search and Destroy and Dawn of War, all finished and clean.
- The full `ctest` passes, 2,362 of 2,362 (Linux, Ninja/GCC).

**Open items** (D-120 part 8)
- For the user: the own decisions marked in D-120 (the maps' measurements and edges, territory and No Man's Land, the
  home objective, areas and objectives "within", the cut-out's polygon within EPS_MM/2, formations refused on maps,
  D-081's order kept, the shipped scenarios left inline, the scan in the zone's frame).
- The manual checks by mouse on Windows: hand deployment on Search and Destroy against the cut-out, and on Dawn of War.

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
