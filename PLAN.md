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

V1 (M0–M13) and the post-V1 milestones M14–M134 are done; Phase 1 of the roadmap ended with M117, Phase 2 with M134, and M135 begins Phase 3. Their full text
(prompts, acceptance checks, results and open items) is in `docs/plan_archive.md`, with the Phase 1 and Phase 2 batch lists; read a section there only when the current milestone needs it. Still open from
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
| M134 | The bot for missions (open items) |

---

## Phase 3 of the roadmap: the batch (M135 onwards)

The roadmap's Phase 3 (`docs/roadmap.md`) musters any army. It covers:
- every faction's datasheets, converted from BSData with a coverage report;
- the rest of the roster data: detachments, enhancements, Warlord rules, allies, transports and attachment lists;
- 25 Muster Armies as validation;
- the army builder for every faction, with a New Recruit import;
- a repeatable data update.

Its rules are the app's section 25 (`docs/gdmissions/core_rules/25_muster_armies.md`, 25.01–25.04; `docs/rules/`
section 25 is the Rules Appendix). With it come 19.01 (attaching), 18.01 (transport capacity), 24.22 and 24.34 (Leader,
Support) and the Tournament Companion's step 1 (the force disposition). Planned with the user on 2026-12-06.

**The user's answers (2026-12-06).**
- **BSData in the repo.** BSData's repositories were removed after a DMCA notice (2026-11-12), and cloud sessions could
  never reach them. The user committed the pinned commit's catalogues to `data/bsdata/` (from a mirror;
  `data/bsdata/source.json` names the commit and the mirror), and the fetch tool reads them there. Every milestone runs
  in the cloud; none needs a run on Windows.
- **All factions at once.** Every faction catalogue is converted and committed: about 1,100 non-Legends datasheets,
  10–15 MB of JSON. Phase 4's faction order (the roadmap's question 5) stays open.
- **Datasheets the engine can't play: committed and flagged.**
  - One that doesn't load is listed in the coverage report and greyed out in the builder, with its reason.
  - One that loads can be mustered. Its refused weapon profiles (D-071) and unimplemented abilities are shown on the
    list and to both players before the game (the roadmap's Phase 4, item 2).
- **Roster import: a structured New Recruit export.** Its JSON, or a BattleScribe `.ros`/`.rosz`, matched by BSData ids.
  Before M141 the user adds one or two samples with a Warlord and enhancements to `docs/datasheets/`.
- **Hull footprints researched.** BSData and Wahapedia give no size for a "Hull" model or a base of "-" or "Unique".
  M136 looks up published dimensions, cites a source for each entry in `tools/hull_footprints.json` and marks it for the
  user's spot-check. A datasheet without a sourced footprint stays unloadable and flagged.
- **Data updates without BSData.** M143 builds the swap-in of a new catalogue set (a mirror or a successor project, if
  one appears) with its diff, and a drift report against Wahapedia's latest export. The data stays at the pin until a
  catalogue source exists.
- **Batch mode: like Phases 1 and 2.** Each milestone starts without asking. A rule the text leaves open is decided
  conservatively and marked "own decision" in that milestone's decision file. Everything else in `CLAUDE.md` holds.

**Own decisions made while planning** (M135's decision file lists them for review):
- **BSData is the only source written into `data/`.** `docs/gdmissions/` and `docs/wahapedia/` are cross-checks: the
  tool compares numbers (DP, dispositions, points, pairings, capacities) and writes only the differences into the
  report. None of their text is copied.
- **"Any army" is matched play without Legends** (the roadmap's answer 3). Legends, Crusade, Boarding Actions and Combat
  Patrol entries are left out and counted as excluded in the report.
- **One folder per BSData catalogue that defines the datasheet:** `data/units/<catalogue>/<datasheet>.json`.
  - A datasheet shared through a library (the Space Marine chapters, the Chaos legions, Genestealer Cults' Brood
    Brothers) is written once.
  - A catalogue's file, `data/catalogues/<catalogue>.json`, lists every datasheet it offers by path.
  - `data/factions.json` stays the custom battles' list until M140.
- **The eleven datasheets of today move into their folders.**
  - They are regenerated at the pinned commit and otherwise stay byte for byte the same.
  - Every path in the repo is rewritten.
  - A user's file with an old flat path (a saved list, the settings) still loads, through a fixed alias table of the
    eleven.
- **The pin is `data/bsdata/source.json`'s commit (`0f90355`),** so the datasheets, detachments and enhancements all
  come from one version until M143 swaps in another set.
- **The sweep tests keep their claims on the eleven.** These are the tests that sweep `data/units/` with "our
  datasheets" claims (D071, D102, D105, D116, D117). Their claims over every datasheet become columns of the report,
  checked against the files by a test.
- **Format-1 army lists keep D-079's checks.** A list with no detachment and no Warlord also keeps a free disposition
  in a mission-pack game, so every older file plays byte for byte as before. A list with detachments is format 2 and
  gets 25's checks. The builder writes format 2.
- **Detachment rules and enhancements are list data in Phase 3.**
  - An enhancement's points count, and its text is shown.
  - Their effects belong to Phase 4 and are listed as not implemented.
  - WARLORD is a keyword on the model (25.04). No rule reads it yet: no mission card does.
- **Units available to an army faction (25.04)** are what its catalogue offers, its own and through its links, with
  BSData's caps per battle size (Imperial Agents' assigned agents and the like). There are no other allies.
- **Unit limits are computed from 25.03 and the keywords.** BATTLELINE and DEDICATED TRANSPORT are doubled and an EPIC
  HERO is 1. BSData's force limits, which are trusted today (D-118), become a cross-check in the report.
- **A "Hull" datasheet loads only with a sourced footprint** in `tools/hull_footprints.json`. Without one it is
  reported as not loading. Hulls stay ovals (D-117; a rectangle is `TODO(hull-rectangle)`).
- **The identity set's `--random-armies 1` keeps drawing from today's ten datasheets,** so the set needs no new
  reference. Any faction is a new arena option.

**What the data holds** (the surveys of 2026-12-06):
- **Datasheets:** Wahapedia lists 1,485, of which 357 are Legends.
- **Detachments:** 256 matched-play ones in 28 faction lists. gdmissions and Wahapedia agree on every DP and
  disposition. DP is 1, 2 or 3 for 109, 113 and 34 detachments, and the 34 at 3 DP each have two dispositions.
  Three chapters have a DP override.
- **Enhancements:** 817, of which 87 are Upgrades and about 15 are for a Leader or Support only.
- **Other:** 1,250 Leader and Support pairings, 128 transports with a capacity, and 19 datasheets that must or cannot be
  the Warlord.
- **Change rate:** 15 data versions in five months (v867–v995, `docs/gdmissions/changelog/`).

**What the catalogues hold** (`data/bsdata/`, checked 2026-12-06): 47 files (36 faction catalogues, 9 libraries, the
game system and `source.json`, about 49 MB).
- **Links:** every catalogue and entry link resolves. The eight Chaos catalogues link "Chaos - Daemons Library", which
  is committed as `Chaos - Chaos Daemons Library.json` (the same id), so the tool resolves links by id (M135).
- **Datasheets:** 1,098 non-Legends (1,012 distinct names); Legends entries are named "[Legends]" (389).
- **Detachments:** all 256, each with its DP (a "Detachment Points" cost), its force dispositions as categories, a "3DP
  Detachment" category and its rule text. The names match gdmissions' apart from punctuation.
- **Enhancements:** 791 with points and an "Enhancements" cost of 1 (Wahapedia: 817). Their stat effects are BSData
  modifiers, for Phase 4.
- **The game system:** the Warlord, Battle Size (Incursion and Strike Force; Onslaught hidden) and Force Disposition
  entries; Leader associations on the datasheets.
- **Transports:** 70 datasheets with a Transport profile (Wahapedia: 91 non-Legends with transport text, of its 128).
- **Bases:** 902 read today; 68 need the tool to read "~32mm", "60mm Flying" or "75x42mm Oval"; 111 are "Hull" and 17
  have no size.
- **Not in BSData:** stratagems (Phase 4 reads them from `docs/wahapedia/`), hull dimensions (M136) and roster samples
  (M141).

**The batch, in order.** Each milestone gets:
- its full section here when it starts (scope, rules, design, acceptance);
- a decision file (D-137 onwards);
- tests named after its rules (`R25_0N_...`; `D119_Coverage`'s list of app rule numbers gains 25.01, 25.02 and 25.04);
- a replay where play changes;
- the full `ctest` and the identity set;
- then a PR merged into `main`.

1. **M135: bulk datasheets and the coverage report** (high).
   - *Tool:* `--all` converts every datasheet of every faction catalogue in `data/bsdata/catalogues/`: its top-level
     entry links and entries of type unit or model, not hidden, not excluded.
     - Catalogue links resolve by id (the Chaos catalogues' "Chaos - Daemons Library").
     - A failure is caught and reported per datasheet instead of ending the run.
     - Output goes under `data/units/<catalogue>/` and `data/catalogues/<catalogue>.json`; the pin is
       `data/bsdata/source.json`'s.
   - *Report:* `docs/dev/coverage/datasheets.md` and `.json`, generated. Per catalogue it counts datasheets listed,
     converted, loaded by the engine, with `list_building`, excluded, and not converted (and why). It lists refused
     weapon profiles and why, and unreadable core abilities.
   - *Repo:* the eleven are moved, with the alias table, and every path is rewritten. The sweeps become recursive
     (`tools/package.ps1` too). The sweep tests keep their claims on the eleven.
   - *Acceptance:*
     - every catalogue converts without a crash;
     - the eleven are byte for byte the same;
     - `D137_Datasheets`: every file loads, or fails, exactly as the report says;
     - the tool's tests on synthetic nodes (the lister, the failure capture, the folders);
     - the full `ctest`, and the identity set unchanged.
2. **M136: the fetch tool's datasheet gaps** (high).
   - *Gaps, from M135's report:*
     - "Hunter" profiles;
     - characteristic modifiers and hidden conditions beyond the unit's own identity;
     - abilities on model and wargear entries;
     - mixed ranged/melee profiles;
     - bases: "~32mm", "60mm Flying" and "75x42mm Oval" read; the hull table researched for the 111 "Hull" and 17
       sizeless datasheets, with a source per entry, marked for the user's spot-check;
     - a weapon name shared with different data.
   - *`list_building` for every faction:* each faction's non-weapon subtrees in place of the Chaos-only list,
     battle-size modifiers beyond Incursion, the copy surcharge, and wargear limits.
   - Points are cross-checked against Wahapedia.
   - *Acceptance:*
     - every datasheet loads unless the report names a data absence (no sourced footprint); the 128 counted before
       and after;
     - every datasheet that loads has `list_building` or a reported reason;
     - the counts before and after are recorded in D-138.
3. **M137: the roster data** (high). Per faction catalogue the fetch tool reads:
   - detachments: DP with the chapter overrides, force dispositions, rule text for display, and the "must include /
     cannot include" restrictions;
   - enhancements: points, Upgrade, the detachment, and restrictions (keywords; Leader or Support only);
   - the Warlord rules;
   - the allies offered and their caps;
   - transport capacities: BSData's Transport profile into M111's `"transport"` block;
   - attachment lists with their detachment conditions (D-109's Pactbound branch).

   The tool cross-checks them against `docs/gdmissions/detachments.md` and Wahapedia (DP, dispositions, enhancement
   points, pairings, capacities) in `docs/dev/coverage/roster_data.md`. The report accounts for the differences the
   catalogue check found: 791 enhancements against Wahapedia's 817, and 70 Transport profiles against its 91
   non-Legends transports.
   - *Acceptance:*
     - every faction's detachments and enhancements are read;
     - the 256 detachments agree, or each difference is listed;
     - the tool's tests pass.
4. **M138: the roster data in core** (high).
   - Types and loading: `core/data/catalogue.hpp`, holding the catalogue's army faction keywords, detachments,
     enhancements, Warlord rules, allies and datasheets.
   - Queries: `available_dispositions`, the units available to an army faction, `enhancements_of`, and a datasheet's
     Warlord rules.
   - Real transports with their capacity, tested beside M111's stand-ins.
   - Every older file stays the same.
   - *Acceptance:* round trips; tests on real data (a transport, a detachment's dispositions, an enhancement's
     restrictions); the full `ctest`.
5. **M139: Muster Armies (25.01–25.04) as validation** (xhigh).
   - *Format 2:* an army list gains `detachments`, `warlord`, an `enhancement` per unit, and `disposition`.
   - *Checks,* each with a rule-cited reason:
     - 25.02: the army faction.
     - 25.03: points, DP, the enhancement limit, unit limits.
     - 25.04, detachments: the army faction's own, each taken once, the Incursion 3 DP exception, and the detachments'
       restrictions.
     - 25.04, the Warlord: a CHARACTER model with the army faction keyword, with "must" and "cannot" both applied.
     - 25.04, support units attached.
     - 25.04, enhancements: on a CHARACTER unit and one CHARACTER model; no EPIC HERO; one per unit; no duplicates;
       Upgrades on any unit, up to three, outside the limit; the enhancement's own restrictions; its points (D-076).
     - The Companion's step 1, in mission-pack games: the disposition is one the detachments give.
   - *Game state:* the WARLORD keyword and the enhancement on the model, as new fields written only when set.
   - The stock lists move to format 2.
   - *Acceptance:* `R25_01`–`R25_04` with the failure cases; format-1 lists unchanged; the full `ctest`; the identity
     set.
6. **M140: the army builder for every faction** (high, client).
   - Every catalogue is a faction, grouped by alliance, with chapters and legions under their parent.
   - Battle size, detachments with DP, the disposition, the Warlord and enhancements.
   - A searchable, filterable add-unit list for hundreds of datasheets, each read once per faction.
   - 25's problems in words; datasheets that don't load greyed out with their reason.
   - A coverage line per list: refused weapons, abilities not implemented.
   - Saves in format 2.
   - *Acceptance:* `M140_*` logic tests on several factions; screenshots under `xvfb-run`; the manual mouse pass on
     Windows listed for the user.
7. **M141: importing a New Recruit roster** (high).
   - The structured export (answer 4), matched by BSData ids to the datasheets, loadouts, detachments, enhancements,
     the Warlord and the disposition.
   - Anything unmatched is listed with its entry.
   - The result is checked by `army_problems`, like a hand-built list.
   - The builder's Import, and the arena's `--army-a <export>`.
   - *Acceptance:* the user's samples import to legal lists, and synthetic exports cover each mismatch.
8. **M142: the bot musters any army** (high).
   - Random legal lists for any faction and battle size: a detachment within DP, a disposition, the Warlord and
     enhancements. Attachments and reserves work as now.
   - The arena's random armies for any pair of factions.
   - A soak: for every faction, a random Strike Force list is built, saved, loaded and deployed, then played bot
     against bot to the end with every action accepted, on the house mission and on the pack.
   - *Acceptance:* the soak is clean for every faction (the second half of Phase 3's "Done when"); the identity set is
     unchanged.
9. **M143: data updates: the swap-in tool and the drift report** (high).
   - `tools/fetch_bsdata.py --swap <dir>` replaces `data/bsdata/` with a new catalogue set and its `source.json`, and
     regenerates everything.
   - It diffs against the committed files and writes the change list, `docs/dev/data_changes/<date>_<sha>.md`:
     datasheets added and removed, points, profiles, keywords, abilities, detachments, enhancements.
   - It re-runs the reports and the stock lists' checks. A list made illegal is reported, not silently changed.
   - The scenarios and replays from before keep their datasheets through frozen copies at the old pin (M128's
     pattern), so every replay and the identity set hold.
   - Tested on a synthetic modified catalogue set; no real swap until a catalogue source exists.
   - A drift report, `docs/dev/coverage/drift.md`, against Wahapedia's latest export (`tools/fetch_wahapedia.py`):
     points, DP, dispositions, enhancements, and datasheets added or removed since the pin.
   - Update `docs/dev/release_and_data.md`, and record Phase 3's "Done when" as checked in `docs/roadmap.md`.

**Done when** (the roadmap): every faction's catalogue converts with a coverage report, and a legal 2,000-point list of
any faction can be built, saved, loaded and deployed.

The order may change when a milestone finds a dependency; say so in the milestone's section.

Open for the user:
- each decision file's "own decision" marks;
- the manual mouse checks of M140 on Windows: pick factions from the alliance tree (a chapter, a Chaos and a Xenos
  one); "Muster as a roster" on a stock list; choose detachments (DP turning red past the limit), the army faction,
  the disposition and the Warlord; give a CHARACTER an enhancement and a unit an Upgrade; search and filter the
  add-unit list, its greyed rows' tooltips, add a unit; read the coverage line's tooltip; save, reload the list; start
  a battle on the house mission and on the mission pack with two rostered lists;
- the manual mouse checks of M141: Import a `.rosz` from `rosters/` and by a typed path, read the import line and its tooltip of unmatched entries, start a
  battle with the imported list;
- check a real New Recruit export (.rosz, and its JSON export) against M141's import (D-143: only synthetic rosters
  built from our catalogues were tested; New Recruit's JSON shape is assumed);
- the spot-check of the researched hull footprints (M136), and of the Titans' (M144, D-146: all four Warhammer
  Warband's ovals since the follow-up, which cites no measurement);
- the corrections' sources (M144, D-146 section 1: `tools/bsdata_corrections.json`; the Munitorum Field Manual values
  were read through a third-party transcription);
- ~~M142 (D-144): Adeptus Custodes can't be drawn~~ *Done in the M142 follow-up (PR #71): 18 of the 21 Feel No Pain
  datasheets are read, Custodes is drawn, and `army_problems` reports what `build_game_state` refuses. Left for Phase
  4: the Cybernetica Datasmith, Lemartes and the Primaris Psyker;*
- the data oddities in the decision files:
  - ~~Canis Rex's 2 models against Wahapedia's 1 (D-138)~~ *Done in M144 (D-146): Sir Hekhtur removed for now (Phase
    4 brings him back as a datasheet of his own with his rule);*
  - ~~the Captain with Jump Pack's "Sustained Hits" with no X (D-138)~~ *Done in M144 (D-146): Sustained Hits 1, a
    correction with its sources;*
  - the 10 enhancements BSData ties to a datasheet or a selection (D-139, D-140);
  - Pactbound Zealots' "same Mark of Chaos" pairings (D-139);
  - the 101 category limits marked unknown (D-139, D-141): *flagged in M144 (D-146) as "legality unverified" in the
    builder, the soak and the arena (all ally caps); reading them is Phase 4's;*
- the Windows workflow wasn't run again after PR #73, which fixed its two failures (line endings of the M141 fixtures),
  so the next Release run is its first full Windows check.

**Reviewed on 2026-12-07** (`docs/dev/reviews/2026-12-07_phase3_review.md`): the list above went to an outside
review, and the user answered (`docs/roadmap.md` answers 20 and 21):
- a corrections table over BSData is allowed;
- next is M144, a Phase 3 fix-up, planned with the user. Its scope, proposed in the review's section 3:
  - Titanicus mustered by "Towering Example";
  - Canis Rex as one model;
  - the corrections table;
  - the Ynnead Warlord check by datasheet ids;
  - "legality unverified" for unknown limits;
  - 25.04's faction-keyword half.

---

## M135: bulk datasheets and the coverage report (D-137)

**Scope:** every datasheet of every BSData catalogue in `data/bsdata/catalogues/` converted at the pin
(`data/bsdata/source.json`, `0f90355`), one folder per catalogue that defines a datasheet, a file per catalogue
listing what it offers, and a generated coverage report with the engine's verdict on each file; the eleven datasheets
of today moved into their folders with an alias table for their old flat paths. Not here: the tool's datasheet gaps the
report finds (M136), the roster data (M137), any change to what loads or how it plays.

**Rules:** none is implemented; the data is section 02's (datasheets) and serves 25.04 (the units an army faction may
include: what its catalogue offers, M138-M139). Decisions: D-070, D-071, D-079 (the tool and the loader), D-105,
D-109, D-115-D-118 (the sweeps' claims), D-137 (this one).

**Design** (D-137 has the details)
- *Tool* (`tools/fetch_bsdata.py --all [--checker <exe>]`):
  - `CatalogueSet`: every catalogue file by file and by id; a catalogue link resolves by id (the Chaos catalogues'
    "Chaos - Daemons Library" is `Chaos - Chaos Daemons Library.json`).
  - What a catalogue offers: its root entry links and entries of type unit or model, then those of the catalogues it
    imports root entries from (transitively, marked `via`); excluded: "[Legends]" and unconditionally hidden entries.
  - Each datasheet converted once, by its entry, in the context of the catalogue that defines it (its links by id,
    then the game system), its stderr captured; an exception is reported for that datasheet and the run goes on.
  - Output: `data/units/<catalogue>/<datasheet>.json` (slugs of the BSData file name and the datasheet name),
    `data/catalogues/<catalogue>.json` (`"kind": "vibehammer-catalogue"`: links, and every datasheet offered with its
    path, exclusion or error); a regenerated file keeps its `fetched` date, a new one gets `source.json`'s.
- *Engine verdict:* `core/data/datasheet_check.hpp` (`check_datasheet_file`, `datasheet_check_json`: loads or the
  reason, `list_building`, refused profiles, unreadable core abilities, and the sweeps' flags: AIRCRAFT, FLY, FRAME,
  Hover, Super-Heavy Walker, hull, surge move) and the executable `wh40k_datasheet_check` (`src/tools/`), which
  `--checker` runs.
- *Report:* `docs/dev/coverage/datasheets.md` and `.json`, generated: totals; per catalogue offered (own, imported),
  converted, loads, with `list_building`, not converted, excluded (Legends, hidden), written in its folder; the
  failures with their reasons and a tally by kind; refused profiles; unreadable core abilities; the flags; the excluded.
- *Repo:* the eleven `git mv`-ed into `data/units/chaos_chaos_space_marines/`, `tyranids/` and
  `imperium_space_marines/`; the alias table `core/data/unit_files.hpp` (`legacy_unit_files`, `canonical_unit_file`)
  read by army lists, factions, scenarios and the resolvers; every path rewritten (historical records excepted); the
  sweep tests over the eleven (`wh40k::test::shipped_unit_files`); the refused-data fixture and `tools/package.ps1`
  recursive.

**Acceptance**
- [x] Every catalogue converts without a crash; a failure is reported per datasheet.
- [x] The eleven are byte for byte the same (regenerated by `--all`).
- [x] `D137_Datasheets`: every file loads, or fails, exactly as the report says; the totals, the catalogue files, the
  pin, the eleven and their old paths.
- [x] The tool's tests on synthetic nodes (`D105_FetchTool`: `D137_Lister`, `D137_Folders`, `D137_Run`).
- [x] The full `ctest`, and the identity set unchanged.

**Results** (D-137 has the details)
- At the pin: 1,088 datasheets offered and not excluded (389 Legends and 10 hidden excluded); 1,087 converted, 1 not
  (Lieutenant, Space Marines: a nested wargear slot without a default crashes D-079's reader); 735 load in the engine,
  178 with `list_building`; 11 refused weapon profiles, 46 unreadable core abilities. The 352 that don't load are
  M136's gaps (no T read 107, "Hull" without a footprint 98, unread bases 78, InSv such as "4+*" 49, no model maximum
  15, and 5 others). 36 faction catalogues and 9 libraries each have a catalogue file; the run takes about 10 s.
- `D137_Datasheets` (12 tests) and `D137_Lister`, `D137_Folders`, `D137_Run` (13 tool tests); the sweep tests over the
  eleven. The full `ctest`: 2,731 tests, all passed.
- The identity set: all thirteen runs, 200 games each (2,600), identical to the reference in every field, all clean;
  the matrix (`--matrix 1 --games 75`) 75 of 75 finished and clean. No replay or save changed.

**Open items**
- For the user: D-137's own decisions and the batch's planning decisions it lists; whether `importRootEntries` is
  transitive (D-137 section 6).

---

## M136: the fetch tool's datasheet gaps (D-138)

**Scope:** the gaps M135's coverage report found in `tools/fetch_bsdata.py`, so that every datasheet at the pin loads
unless BSData lacks the data (a hull without a sourced footprint, a model type without any profile), and every one that
loads has `list_building` or a reported reason; the hull table researched; the points cross-checked against
`docs/wahapedia/`. Not here: the roster data (M137), datasheet abilities' effects (Phase 4), the z axis.

**Rules:** app 04.01.03 (Multiple Weapon Profiles: a Hunter profile can only target units with the specified keywords,
D-093), 02 (datasheets: characteristics, wargear, bases), 17.02 (a model without a base plays on its hull, D-117), 25.03
(points and the unit limits of a battle size, D-118). Decisions: D-070, D-071, D-079, D-105, D-117, D-118, D-137, D-138.

**Design** (D-138 has the details)
- *Profiles:* a model type without its own Unit profile takes the unit's (one, or the one named after it, or the one
  no other model type is named after, or a same-named model type's); InSv "N*" (an ability's conditional save) keeps
  only its unconditional part; a characteristic modifier is applied when its conditions are known for the datasheet
  as fetched (ancestors, other game modes, Crusade and weapon modifications, detachments and enhancements not chosen);
  `set`, `increment`, `decrement` and `append` are read.
- *Weapons:* "Hunter: X/Y" profiles are written as `"hunter": [...]` keywords and loaded (04.01.03): such a profile
  can only target a unit with one of them (shooting and fighting); a weapon name shared with different data gets the
  model type's name (or a number) appended; a mixed ranged/melee weapon keeps a type per profile.
- *Abilities* on model and wargear entries are written in `"entry_abilities"` (display only, never typed or applied).
- *Bases:* "Nmm Flying", "~Nmm", "AxBmm Oval" read; a "Hull", "-", "Unique" or missing base takes a footprint from
  `tools/hull_footprints.json`, keyed by datasheet and model type, each entry with its source and `"spot_check"`.
- *The crash:* a nested wargear slot without a default (the Lieutenant) reads its first entry (done instead: the slot
  fails with a reason, so the datasheet converts and loads; D-138 section 6).
- *`list_building`:* copy limits in scope roster, size brackets in scope self, battle-size modifiers on the copy limit
  (Strike Force and Incursion), visibility modifiers dropped, the copy surcharge's other shapes, the non-weapon subtrees
  of every faction; a datasheet without `list_building` names the first reason in the report.
- *Report:* load failures split into gaps and data absences; Hull/sizeless counts (sourced, unsourced); the
  `list_building` reasons; the points cross-check against Wahapedia (`datasheets_models_cost.csv`).

**Acceptance**
- [x] Every datasheet loads unless the report names a data absence; the 128 Hull and sizeless datasheets counted
  before and after.
- [x] Every datasheet that loads has `list_building` or a reported reason.
- [x] The counts before and after recorded in D-138.
- [x] The eleven byte for byte the same (or D-138 says why), every replay and the identity set unchanged.
- [x] `R04_01_03_Hunter*` tests; the tool's tests on synthetic nodes for each gap; `D137_Datasheets`; the full `ctest`.

**Results** (D-138 has the details)
- At the pin: 1,086 datasheets listed (2 Crusade variants now excluded), all 1,086 converted (the Lieutenant too); 968
  load (M135: 735), 509 with `list_building` (178); the 118 that don't load are data absences the report names (116
  hull or sizeless datasheets with no sourced footprint, 2 model types with no Unit profile in BSData), 0 gaps; the 459
  that load without `list_building` each name their reason. Sizeless: 126 datasheets, 10 sourced (the Rhino kit), 116
  unsourced. 14 refused weapon profiles (abilities the engine doesn't know, on datasheets that now load), 46 unreadable
  core abilities. Points against Wahapedia: 507 agree, 1 differs (Canis Rex), 1 not in Wahapedia.
- The eleven: nine byte for byte the same; the Chaos Lord and the Chaos Terminator Squad gain a display-only
  `"entry_abilities"` block, which the loader ignores.
- Tests: `R04_01_03_Hunter` (4), `D138_Hunter` (4), `D138_OptionalSlots` (2), `D138_Report` (1); the tool's `D138_*`
  classes (29 tests). The full `ctest`:
  2,741 tests, all passed (93 disabled).
- The identity set: all thirteen runs, 200 games each (2,600), identical to the M135 binary in every field, all clean;
  the matrix (`--matrix 1 --games 75`) 75 of 75 identical, finished and clean. No replay or save changed.

**Open items**
- For the user: D-138's own decisions; the Rhino kit's footprint (115 x 75 mm, `"spot_check": true`); the 116 hull and
  sizeless datasheets that need a measured footprint (the report lists them; GW publishes none and the cloud session
  could read no page); Canis Rex's model count; the Captain with Jump Pack's "Sustained Hits" with no X in BSData.

---

## M137: the roster data (D-139)

**Scope:** per faction catalogue, the roster data the fetch tool reads from `data/bsdata/` at the pin (`0f90355`) and
writes into the catalogue's file (`data/catalogues/<catalogue>.json`): its detachments (DP with any chapter override,
force dispositions, rule text for display, the "must / cannot include" restrictions), its enhancements (points, Upgrade,
the detachment, the bearer's restrictions, the pairings they add), the Warlord rules of its datasheets, the allies it
offers with their caps, and the pairings its detachments add (D-109's Pactbound branch); BSData's Transport profiles
read into M111's `"transport"` block of the datasheet files; a generated cross-check against `docs/gdmissions/` and
`docs/wahapedia/` (`docs/dev/coverage/roster_data.md` and `.json`). Not here: loading any of it into core (M138),
checking an army list against it (M139), the effects of detachment rules and enhancements (Phase 4).

**Rules:** app 25.03 (DP and the enhancement limit per battle size), 25.04 (detachments available to the army faction
and their restrictions; units available; the Warlord, "must" and "cannot"; enhancements: CHARACTER units, Upgrades),
19.01 (forming attached units: the pairings a detachment or an enhancement adds), 18.01 (transport capacity), the
Tournament Companion's step 1 (a detachment's force dispositions). Decisions: D-079, D-109, D-113, D-118, D-137,
D-138, D-139 (this one).

**Design** (D-139 has the details)
- *A roster context* (`RosterContext`): BSData's conditions evaluated for one army: the primary catalogue (a faction
  catalogue), the battle size (Incursion or Strike Force), the detachments and enhancements chosen, matched play (no
  Crusade or Boarding Actions force), the configuration toggles off; anything else (another unit in the army, the
  loadout) is unknown, never guessed.
- *Detachments:* the entries with a "Detachment Points" cost reachable from the catalogue's root (its own and through
  its links), not hidden for it; `dp` (as the catalogue pays it, a DP cost modifier keyed on the army applied; then
  `dp_bsdata`, the entry's own cost),
  `dispositions` (the five categories, core's file names), `three_dp`, `tags` (a category with a roster maximum of 1:
  "cannot be taken with another <tag> detachment"), `rules` (name and text, from its rules, rule links and ability
  profiles), and its restrictions read by evaluating every offered datasheet's hide with and without it
  (`cannot_include`, `only_with`), its `errors` (BSData's error modifiers that name it), and `attachments` (a leader's
  whole list while it is chosen, where it differs from the datasheet's `"bodyguards"`, with the candidates that can't
  be known before mustering).
- *Enhancements:* the entries with an "Enhancements" cost of 1 (and an "Enhancements" group's entries without it,
  `uncosted`) visible with one of the catalogue's detachments, where they sit or through a group that links them:
  `points`, `detachments`, `upgrade` (BSData halves and thirds the second and third copy's Enhancements cost), `max`,
  `bearer` (the hide conditions on the bearer as keywords and datasheets, all/any/not), `text`, `attachments`.
- *Warlord:* each offered CHARACTER datasheet's Warlord entry: `must` (a minimum of 1), `cannot` (no Warlord entry, or
  hidden), or unknown with the reason.
- *Allies:* the catalogues whose datasheets the catalogue imports (D-137's `via`) with their counts, and every
  category limit in its context that covers offered datasheets, per battle size (points or units), with its detachment
  variants.
- *Transports:* a Transport profile's text (or an Abilities profile that states a transport capacity) parsed into M111's block (capacity, keywords, excluded keywords, costs) when
  it fits that form and the datasheet is a one-model TRANSPORT; otherwise its text is written as `"transport_text"`
  (display only) and the report names why.
- *Report:* `docs/dev/coverage/roster_data.md` and `.json`, generated by `--all`: per catalogue the counts; the
  detachments against gdmissions and Wahapedia (DP, dispositions, chapter DP); the enhancements against Wahapedia
  (points, Upgrade, detachment) with the 791/817 accounted for; the transports against Wahapedia (capacity) with the
  70/91 accounted for; the pairings enhancements add against Wahapedia's `support_leader` column; the Warlord rules
  against the datasheets' text.

**Acceptance**
- [x] Every faction's detachments and enhancements are read.
- [x] The 256 detachments agree with gdmissions and Wahapedia, or each difference is listed.
- [x] The tool's tests pass (`D105_FetchTool`: `D139_*` on synthetic nodes), and `D139_RosterData` checks the files
  against the report.
- [x] The eleven byte for byte the same, every replay and the identity set unchanged; the full `ctest`.

**Results** (D-139 has the details)
- 256 detachments (109 at 1 DP, 113 at 2, 34 at 3): 255 agree with gdmissions and Wahapedia on DP and force
  dispositions, the other is a spelling (gdmissions' "Brood Brothers Auxilia"); Wahapedia's three chapter DP overrides
  (Stormlance Task Force at 2 DP) are not in BSData (1 DP), listed.
- 806 enhancements (BSData's 791 with the cost, 2 entry links with it, 17 uncosted: 16 of them Agents'; 82 Upgrades):
  807 of Wahapedia's 817 match in the same detachment (18 by a close spelling), 1 differs in points, 3 in Upgrade; the
  10 others BSData ties to a datasheet or a selection, not a detachment (not read).
- Pairings: 13 enhancements change 33 leaders' lists (all 13 agree with Wahapedia's `support_leader`); Pactbound
  Zealots changes 21 to "the same Mark of Chaos", unread.
- The Warlord: 17 must, 30 cannot everywhere (100 more only as allies); 28 of Wahapedia's 29 agree (The Silent King's
  "must" is not in BSData).
- Allies: 123 imports and 315 category limits per battle size.
- Transports: 81 datasheets state a capacity (the plan's 70 Transport profiles and 11 Abilities profiles or legion
  copies): 53 as M111's block, 28 as `transport_text`; 65 names, as Wahapedia's 91 non-Legends rows; every capacity
  agrees.

**Open items:** the 10 enhancements outside a detachment's conditions and the 28 transport texts (M138 decides whether
core reads them); Pactbound Zealots' Mark of Chaos pairings; Stormlance Task Force's chapter DP (BSData's 1 stands).

---

## M138: the roster data in core (D-140)

**Scope:** core reads the catalogue files M135 and M137 wrote (`data/catalogues/<catalogue>.json`) into typed data
(`core/data/catalogue.hpp`): the datasheets a catalogue offers, its detachments, enhancements, Warlord rules, allies
and category limits, and the army faction keywords derived from its datasheets; the queries an army list needs
(`available_dispositions`, the units available to the army faction, `enhancements_of` with each enhancement's bearer
restriction, 19.01's pairings, a datasheet's Warlord rule); real transports with their capacity, tested beside M111's
stand-ins; the transport texts as display data. Not here: checking an army list (M139), the builder (M140), the effects
of detachment rules and enhancements (Phase 4).

**Rules:** app 25.02 (the army faction), 25.03 (DP and the battle sizes), 25.04 (detachments and their restrictions,
units available, the Warlord's "must" and "cannot", enhancements and Upgrades), app 02.01.01 (a datasheet name is a
keyword), 19.01 (the pairings a selection adds), 18.01 (transport capacity), the Tournament Companion's step 1.
Decisions: D-109, D-113, D-118, D-137, D-139, D-140 (this one).

**Design** (D-140 has the details)
- *Reading:* `parse_catalogue` is strict (an unknown or missing field is a `DataError`) and `to_json` writes the file's
  form back, so every file round-trips exactly. `load_catalogue` / `load_catalogues` also read each offered datasheet
  file's keywords into `Catalogue::derived` (not written, ignored by `==`).
- *25.02:* `army_faction_keywords`: the faction keywords of the CHARACTER datasheets the catalogue offers that may be its
  Warlord (own decision).
- *Queries:* `available_dispositions`; `unit_availability_problem` / `available_units` (excluded, `only_with`,
  `cannot_include`); `category_limit_cap`; `enhancements_of` and `find_enhancement` by name and detachment;
  `bearer_facts`, `bearer_allows`, `enhancement_bearer_problem`; `bodyguards_with`; `warlord_rule`.
- *Transports:* M111's block already loads (22 real transports load in the engine); `Datasheet::transport_text` holds
  the 28 texts the block can't, for display only (no capacity).

**Acceptance**
- [x] Every catalogue file loads and writes back equal; `BearerCondition` round-trips; corrupt files are refused
  (`D140_Catalogue`).
- [x] Tests on real data: a detachment's dispositions, the units a detachment allows or rules out, an enhancement's
  restrictions (keyword, datasheet, model), the pairings, the Warlord rules, the army faction keywords
  (`R25_02_*`, `R25_04_*`, `R19_01_*`).
- [x] Real transports: the Space Marines' Rhino and Repulsor in M111's fixture (capacity, eligibility, spaces, a
  Tactical disembark), the Sororitas Rhino's text without a capacity (`R18_01_*`, `R18_04_*`).
- [x] Every older file byte for byte the same, every replay and the identity set unchanged; the full `ctest`.

**Open items:** the 10 enhancements BSData ties to a datasheet or a selection (not in the files: the fetch tool must
read them first); the 28 transport texts stay display only; Pactbound Zealots' Mark of Chaos pairings.

---

## M139: Muster Armies (25.01-25.04) as validation (D-141)

**Scope:** army list format 2, the roster of app 25.01-25.04 and the Tournament Companion's step 1, checked against the
faction's catalogue (M138) by `army_problems`, each problem rule-cited; the Warlord and the enhancements carried into the
game (the WARLORD keyword and the enhancement on the model); the four stock lists in format 2. Format-1 lists keep
D-079's checks and play byte for byte as before. Not here: the builder's roster editing (M140: it keeps a format-2
list's roster as loaded and shows its problems), random format-2 lists (M142), the effects of detachment rules and
enhancements (Phase 4).

**Rules:** app 25.01 (the roster), 25.02 (the army faction), 25.03 (points, DP, the enhancement limit, unit limits:
BATTLELINE and DEDICATED TRANSPORT doubled, EPIC HERO 1), 25.04 (detachments: the army faction's own, each once, the
Incursion 3DP exception, their must/cannot-include restrictions; units available; the Warlord with "must" and "cannot";
leader and support units attached by 19.01; enhancements: CHARACTER units and one CHARACTER model, no EPIC HERO, one per
unit including attached units, no duplicates, Upgrades on any unit, up to three, the second and third outside the
limit, the enhancement's own restrictions, its points), the Companion's step 1 (the force disposition one of the
detachments gives). Decisions: D-076, D-079, D-109, D-112, D-113, D-118, D-139, D-140, D-141 (this one).

**Design** (D-141 has the details)
- *Format 2* (`ArmyList::roster`, an `ArmyRoster`; nullopt is format 1): `"format": 2` with `"army_faction"` (25.02: a
  faction keyword), `"detachments"`, `"disposition"` and `"warlord"` (`{"unit", "model"}`), and per unit
  `"enhancement"` (`{"name", "detachment", "model"}`: the detachment where two selected ones share the name, no model
  for an Upgrade on a non-CHARACTER unit). Strict: a format-1 file with
  a roster field, or a format-2 one with an unknown or ill-typed field, is refused.
- *The catalogue:* `data/factions.json` names each faction's (`"catalogue"`); `load_factions` reads it
  (`Faction::loaded`, not in JSON, ignored by `==`).
- *Checks* (`core/data/muster.hpp`, called by `army_problems` for a format-2 list): 25.01 the roster's records; 25.02
  the army faction; 25.03 points (enhancements counted: D-076), DP, the enhancement limit, unit limits computed from
  the keywords (`roster_unit_limit`, BSData's lower force limit as the datasheet's own restriction); 25.04 detachments,
  units available and category limits (D-139), the Warlord, attachments by `bodyguards_with`, enhancements; the
  Companion's step 1 (`disposition_problem`, also for a mission-pack game's disposition).
- *Game state:* `Model::warlord` and `Model::enhancement`, written only when set; the scenario's unit `"warlord"`,
  `"enhancement"` and `"bodyguards"` (the roster's 19.01 list where it differs from the datasheet's); WARLORD is a keyword
  of that model (`model_has_keyword`).
- *Stock lists:* format 2 with detachments, an army faction, a disposition and a Warlord, and no enhancement (their
  points and play stay as they were). The arena plays them on the mission pack without their rosters (every pairing of
  the matrix); the builder starts from them without their rosters (until M140) and keeps a roster loaded from a file
  (the Warlord follows its unit, the points and problems are the roster's).

**Acceptance**
- [x] `R25_01`-`R25_04` and the Companion's step 1, each check with its failure cases (`tests/m139_muster_test.cpp`;
  the builder's `M139_Builder`).
- [x] The new state fields and format 2 round-trip; older files read and write byte for byte the same.
- [x] Format-1 lists unchanged (D-079's checks); every replay and the identity set unchanged (2,600 games and the
  matrix's 75 identical to the M138 reference); the full `ctest`.
- [x] `D119_Coverage` lists 25.01.

---

## M140: the army builder for every faction (D-142)

**Scope:** the custom battle's army builder offers every faction catalogue of `data/catalogues/` as a faction, grouped by
alliance with the Space Marine chapters under Space Marines; it edits a list's roster (battle size, army faction,
detachments with their DP, the force disposition, the Warlord, enhancements) with 25's problems in words; its add-unit
list is searchable and filterable over a catalogue's datasheets, each read once, with those the engine can't load or the
roster can't take greyed out with the reason; each list has a coverage line (refused weapons, abilities, detachment
rules and enhancements the engine doesn't play); a list it starts or musters saves in format 2. Not here: importing a
New Recruit roster (M141), random lists of any faction and the soak (M142), the effects of detachment rules and
enhancements (Phase 4).

**Rules:** app 25.01-25.04 (the roster, the army faction, the battle size's points, DP, enhancement limit and unit
limits, detachments, units available, the Warlord, enhancements) and the Companion's step 1 (the disposition), all
checked by core's `army_problems` / `muster_problems` (M139); D-071 (refused profiles), D-079 (format-1 lists).
Decisions: D-024, D-079, D-135, D-137, D-140, D-141, D-142 (this one).

**Design** (D-142 has the details)
- *Factions* (`core/data/faction_index.hpp`): `faction_index` reads the faction catalogues without their datasheets
  (the libraries left out): an id (`data/factions.json`'s for its two, else the file's stem), the name, the alliance
  (the BSData name's first part; Xenos otherwise), the parent of a chapter (a catalogue importing the root entries of
  one of its name family), the counts; `catalogue_faction` makes a `Faction` of one. `data/factions.json` is kept: older
  files, the settings, the arena and the random armies read it as before.
- *The builder* (`client_2d/logic/army_builder.hpp`): `faction_choices`, `ensure_faction` (a faction loaded the first time
  a list needs it), `start_roster` (muster a format-1 list: an unedited stock list takes its stock roster),
  `set_army_faction`, `set_detachment`, `set_roster_disposition` (the pack's disposition follows), `set_warlord`,
  `set_enhancement`, with `roster_view`, `warlord_options` and `enhancement_options` (each choice refused by core's muster
  checks on the trial roster); `add_list(side, AddUnitFilter)` (search, a unit-type keyword, "can add") and
  `add_filter_keywords`; `coverage`. Per-datasheet facts, catalogues and the index are read once per builder; the
  problems of both lists are kept until a list or the pack changes.
- *The screen* (`client_2d/army_builder_screen.cpp`): the faction combo as a tree by alliance, the roster row (army
  faction, detachments as checkboxes with DP, the disposition, the Warlord, enhancements x / y), "Muster as a roster",
  the add-unit popup (search, type filter, "Can add", a table with the reason, coverage and keywords in tooltips), a unit's
  enhancement, the coverage line under the problems; flags `--open-add` and `--open-detachments` for screenshots.

**Acceptance**
- [x] `M140_*` logic tests on several factions (`tests/client/m140_test.cpp`): the 36 factions by alliance with 11
  chapters; a legal list each of Orks, Necrons, Blood Angels, T'au, Death Guard and the Adepta Sororitas through the
  builder's edits; detachments, DP, dispositions and the army faction; the Warlord and enhancements with core's
  refusals, an EPIC HERO none; the add-unit search, filter and greyed datasheets; each datasheet read once; the coverage
  line; format 2 saved and loaded, the stock lists format 1 until mustered; the roster's disposition in the pack; an army
  file of any faction from the command line.
- [x] Screenshots under `xvfb-run` (1600x1000 and 1280x800: the builder, the add-unit search, the detachments), looked
  at; not committed (no milestone commits them).
- [x] Every older file, replay and the identity set unchanged (`data/factions.json` kept; M75's settings test names a
  faction that still doesn't exist); the full `ctest`.
- [ ] The manual mouse pass on Windows: "Open for the user" above.

---

## M141: importing a New Recruit roster (D-143)

**Scope:** an army roster exported by New Recruit or BattleScribe (a `.ros`, the roster XML; a `.rosz`, a zip holding
one `.ros`; New Recruit's JSON export, read as the same schema in BSData's JSON form) becomes a format-2 army list of
the faction whose catalogue the export's force names: its battle size, the datasheets (each unit with its model types
and loadouts), the detachments, the force disposition, the Warlord and the enhancements, all matched by BSData ids
(model types and wargear by name within the matched datasheet, which our files keep no ids for). Anything the import
can't place is listed with its entry (the names down to it, its `entryId` and why). The list is then checked by
`army_problems` like a hand-built one. The builder's Import and the arena's `--army-a <export>` / `--army-b`. Not here:
attachments, strategic reserves and transports (an export records none: they are set in the builder), New Recruit's
own text or HTML printouts, random lists (M142), detachment rules and enhancement effects (Phase 4).

**Rules:** app 25.01-25.04 (what the roster records: army faction, battle size, detachments, units, the Warlord,
enhancements) and the Tournament Companion's step 1 (the disposition), checked by M139's `army_problems` /
`muster_problems`; no rule of its own. Decisions: D-079, D-109, D-137, D-139, D-140, D-141, D-142, D-143 (this one).

**Design** (D-143 has the details)
- *No new dependency:* a small XML reader (`core/data/xml_reader.hpp`: elements, attributes, text, entities, CDATA and
  comments, into BSData's JSON convention: attributes as keys, a container element as an array, text as `"$text"`)
  and a zip reader with an RFC 1951 inflater (`core/data/zip_reader.hpp`: stored and deflated entries, the central
  directory, CRC-32 checked; no Zip64, no encryption). Both take bytes and touch no file.
- *The export* (`core/data/roster_export.hpp`): `parse_roster_export(bytes)` tells a zip (`PK`), XML (`<`) and JSON
  (`{`) apart and reads BattleScribe's roster schema (`roster` > `forces` > `force` > `selections` > `selection`, with
  `entryId`, `entryGroupId`, `number`, `type`, `costs`, `categories`) into `RosterExport`; strict on structure
  (`DataError`), lenient on what it doesn't need.
- *The import* (`core/data/roster_import.hpp`): `import_roster(export, faction, resolve)` matches each force-level
  selection by the parts of its `entryId` (BattleScribe's `link::target` chain) against the catalogue's datasheets,
  detachments and enhancements (M137's ids), and the game system's battle sizes and force dispositions (a fixed table
  of the pinned ids); within a unit, model selections by model type name and upgrades by wargear option or weapon name
  (a child's `number` is the total over its parent's models), the Warlord by the game system's Warlord entry; the army
  faction from the Warlord's faction keywords (25.02). `RosterImport` holds the list and the unmatched entries.
- *Outside core* (`client_2d/logic/roster_file.hpp`): reading the file, finding the faction by the export's catalogue
  id (`FactionIndexEntry::bsdata_id`: data/factions.json's two by their ids, any other catalogue a faction as M140's),
  then the import. The builder's `import_roster` (and `load` of an export), the screen's Import (files in `rosters/`
  under the data root, or a typed path) with the unmatched entries in a popup; the arena's `--army-a` / `--army-b`
  read an export by its extension or content, adding its faction.
- *Fixtures:* `tests/data/rosters/`, built from our catalogues by `tests/data/rosters/make_fixtures.py` (committed with
  its output): a legal Strike Force Chaos Space Marines roster (two detachments, the disposition, a Warlord, two
  enhancements) as `.ros`, `.rosz` and JSON, and one export per mismatch.

**Acceptance**
- [x] The XML reader, the inflater (stored, fixed and dynamic Huffman blocks; Python's `zlib` output) and the zip reader,
  each with their failure cases (`D143_Xml`, `D143_Inflate`, `D143_Zip`).
- [x] The legal roster imports, in each format, to the same legal list (no unmatched entry, no `army_problems`), and
  plays on the house mission and the pack (`M141_Import`); each mismatch fixture lists its entry; a matched but illegal
  roster is reported by `army_problems` (25.03, 25.04).
- [x] The builder's Import and the arena's `--army-a <export>` (`M141_Builder`, an arena run).
- [x] Every older file, replay and the identity set unchanged; the full `ctest`.
- [ ] A real New Recruit export checked: none in `docs/datasheets/` (only HTML printouts), so "Open for the user".


---

## M142: the bot musters any army (D-144)

**Scope:** random legal format-2 lists (a roster) for any faction catalogue and either battle size; the arena's random
armies for any pair of factions, on the house mission and on the mission pack; a soak that musters, saves, loads,
deploys and plays a random Strike Force roster of every faction, bot against bot, to the end; the engine and bot
failures it finds, each fixed with a test named after its rule or decision, or, when a fix needs a whole new rule area,
the datasheet excluded from random lists with a reported reason and listed for Phase 4. Not here: choosing a good army
(the bot's list building is random, as D-079's), detachment rules and enhancement effects (Phase 4), the builder (M140).

**Rules:** app 25.01-25.04 (the roster: army faction, battle size, detachments within DP, units available, unit and
category limits, the Warlord, enhancements and their limit) and the Tournament Companion's step 1 (the disposition),
all checked by M139's `army_problems` / `muster_problems`; 19.01, 24.22, 24.34 (support units attached), 18.01 (each
DEDICATED TRANSPORT carries a unit), 20.01 and 23.01 (reserves, AIRCRAFT) as the bot's Muster step does them now.
Decisions: D-079, D-109, D-112, D-113, D-116, D-118, D-136, D-141, D-142, D-143, D-144 (this one).

**Design** (D-144 has the details)
- *Core* (`core/data/random_roster.hpp`): `random_roster_army(faction, resolve, seed, size)` draws, deterministically
  from `seed` (D-079's SplitMix64): detachments within the battle size's DP (an Incursion army's 3DP detachment alone;
  a tag's maximum kept), a disposition they give, an army faction keyword, a Warlord unit (a CHARACTER datasheet with
  that keyword that may be the Warlord), then random units of the units available (25.04) within the points and 25.03's
  limits, enhancements up to the limit on CHARACTER units (Upgrades on any unit) within their bearer conditions, every
  support unit attached to a bodyguard it can lead, every DEDICATED TRANSPORT given a unit to carry, each attempt kept
  only when `army_problems` is empty. `random_roster_exclusions()`: the datasheets left out with their reason (Phase 4).
  The format-1 `random_army` is untouched, so the identity set's `--random-armies 1` keeps its ten-datasheet pool.
- *The arena:* `--faction-a <id|any>` / `--faction-b <id|any>` with `--random-armies 1` draw random rosters of those
  factions (`any`: a faction per game, from the seed); `--mission-pack roster[,<layout>]` plays them on the pack with
  the dispositions their rosters record. `--soak 1` runs the soak (below); the bots' Muster step (`attach`,
  `reserves`, 23.01) works on a roster as on any list.
- *The soak* (`ai/soak.hpp`, `--soak 1`): for every faction of the faction index (D-142) in order, a random Strike
  Force roster is built (its seed from the run's seed and the faction), written as an army file, read back (equal, and
  legal), and played against the next faction's roster: once on the house mission (the objective scenario's block, the
  auto-layout) and once on the pack (the rosters' dispositions, a layout of the matchup), every action accepted and the
  game finished. A test plays a sample (`D144_Soak`); the full run's results are recorded in D-144.

**Acceptance**
- [x] `D144_RandomRoster` (`tests/m142_random_roster_test.cpp`): a random roster of every drawable faction at both
  battle sizes is legal, deterministic, saved and loaded the same; its parts (DP, disposition, Warlord, enhancements,
  support units attached, transports); the Titanicus catalogues not musterable and Adeptus Custodes not drawn, with why.
- [x] The arena's random rosters for any pair of factions, on the house mission and the pack (`D144_Arena`; Release runs
  of 100 games with `any`, by hand, over terrain and on the pack, all clean).
- [x] The soak (`D144_Soak` a sample; the full run `--soak 1 --games 3` at Strike Force): 33 of 33 drawn factions clean,
  house mission 99 of 99 games and pack 99 of 99 clean. Its finding (a roster legal by `army_problems` that
  `build_game_state` refuses: an unreadable Feel No Pain) is settled by leaving those 21 datasheets out for Phase 4,
  which leaves Adeptus Custodes undrawn; the two Titanicus catalogues can't be mustered (no detachment, D-140). D-144
  has the list.
- [x] The identity set unchanged (2,600 games and the matrix's 75 identical to M141, all clean); every replay holds; the
  full `ctest`.
- No replay: no fixed flow plays differently (as M139-M141).

**Addendum: the M142 follow-up (D-144 follow-up; run after M142 and before M143, an order change).** Phase 3's "Done
when" needs a legal 2,000-point list of any faction built, saved, loaded and deployed; M142's soak left two gaps, settled
here: (1) 24.12 Feel No Pain with a condition ("Feel No Pain 5+ against mortal wounds", "... against psychic attacks",
both), named by the fetch tool from the datasheet's own text (BSData's "Feel No Pain 5+*": the Custodes' Aegis of the
Emperor) and applied by core only to wounds of that origin (`WoundOrigin`: a mortal wound, a [PSYCHIC] weapon's attack);
18 of section 5's 21 datasheets are readable, the Datasmith, Lemartes and the Primaris Psyker stay refused with their
reason; Adeptus Custodes is drawn; (2) `army_problems` reports `build_game_state`'s refusal of a unit
(`unit_problems` starts with `refused_ability_problem`), checked on every catalogue's datasheets.
- [x] `R24_12_FeelNoPain` and `D144_FeelNoPainCondition` (`tests/m142_feel_no_pain_condition_test.cpp`): the form, the
  condition on and off (a mortal wound against a normal one, a psychic attack against another), paced and inline, the
  datasheets, and the agreement of `army_problems` with `build_game_state` on every catalogue's datasheets.
- [x] `D144_RandomRoster.EveryFactionThatCanBeMusteredIsDrawnCustodesToo`; the soak with Custodes (D-144 follow-up): 34 of 34 factions clean,
  house 102 of 102 games and pack 102 of 102.
- [x] The identity set unchanged; the full `ctest`; every older file and replay the same.
---

## M143: data updates: the swap-in tool and the drift report (D-145)

**Scope:** the last milestone of Phase 3: a repeatable data update without BSData. `tools/fetch_bsdata.py --swap <dir>`
moves `data/bsdata/` to a new catalogue set (a mirror or a successor project, when one appears), regenerates everything
`--all` writes, writes the change list and checks the stock lists against the new data; what older files need stays at
the old pin through frozen copies (M128's pattern, D-130), so every replay and the identity set hold after a swap. A
drift report against Wahapedia's latest export says what has moved since the pin. Phase 3's "Done when" is recorded.
Not here: a real swap (no new catalogue source exists; `data/bsdata/` stays at `0f90355`), moving the stock lists or
the identity set to new data (a later milestone's step after a swap, D-145), and anything Phase 4 reads.

**Rules:** none new. The checks a swap re-runs are M139's (`army_problems`: app 25.01-25.04, the Companion's step 1;
D-079 for format 1). Decisions: D-130 (frozen copies), D-137, D-138, D-139, D-142, D-144, D-145 (this one).

**Design** (D-145 has the details)
- *`--swap <dir>`* (`<dir>` laid out as `data/bsdata/`: `source.json` naming a different `"commit"`, and `catalogues/`
  with the game system): in order, (1) a snapshot of the generated data as committed (datasheets by BSData id, each
  catalogue's detachments and enhancements); (2) the freeze: every datasheet and catalogue file an older file names
  (the JSON files under `data/` and `tests/data/` outside the generated folders: scenarios, army lists, `data/factions.json`),
  with each frozen catalogue's own datasheets, copied to `data/frozen/<old commit, 12>/units/...` and `.../catalogues/...`;
  (3) the new set replaces `data/bsdata/` and everything is regenerated (`--all`, with `--checker` the coverage report);
  (4) with `--checker`, the stock lists (`data/armies/`) are checked against the new data (`wh40k_datasheet_check --lists`:
  `army_problems`), problems reported, the lists not changed; (5) the older files are rewritten to name the frozen
  copies (each path token exactly, nothing else changes); (6) the change list `docs/dev/data_changes/<date>_<commit, 7>.md`
  and `.json`: datasheets added, removed and renamed, and per datasheet points, profiles, keywords and abilities; per
  catalogue detachments (DP, dispositions) and enhancements (points); the stock lists' problems; the frozen files.
  `--root` runs it on a copy of the repo (the tests).
- *Core:* `unfrozen_path` (`core/data/unit_files.hpp`): a frozen copy's path read as the live one it was copied from;
  `faction_index` gives `data/factions.json`'s ids to the live catalogue of the same file (D-142) also after a swap, so
  the two D-079 factions keep their ids, at the old pin, and a list's faction resolves as before.
- *The checker:* `wh40k_datasheet_check --lists <root> <listing>` (each army list's problems) and `--states <root>
  <listing>` (each scenario's built state), for the swap and its test.
- *The drift report:* `python tools/fetch_bsdata.py --drift <export dir>` writes `docs/dev/coverage/drift.md` and
  `.json`: what changed in Wahapedia between the export of the cross-checks (`docs/wahapedia/`, the baseline closest to
  the pin) and the latest one: points, datasheets added or removed, detachments (DP, dispositions, the chapter
  overrides), enhancements (points), each with our value at the pin.

**Acceptance**
- [x] `D145_SwapParts` (`tools/test_fetch_bsdata.py`, CTest `D105_FetchTool`): the older files, the frozen set's
  closure, the exact rewrite and its inverse, the refusals, the change list's readers, on synthetic files.
- [x] `D145_Swap` (the same file and CTest): the swap on a synthetic modified catalogue set (a
  copy of the Tyranids catalogues and the game system with a points change, a changed profile, a removed and an added
  datasheet) in a copy of the repo's data: the change list names each edit, the frozen copies are the old files with
  their paths rewritten, every older file reads back byte for byte once its frozen paths are mapped back, a refused swap
  (same commit, no game system) changes nothing.
- [x] `D145_SwapStates` (CTest, with the checker): every scenario's built state and every army list's problems at the
  swapped copy equal the repo's; the identity runs at the swapped copy equal the repo's (D-145 records the run).
- [x] `D145_Frozen` (`tests/m143_frozen_test.cpp`): `unfrozen_path`, and the faction index's ids with frozen copies.
- [x] `D145_Drift` (`tools/test_fetch_bsdata.py`): the drift report's readers on synthetic exports; the report written
  against Wahapedia's latest export.
- [x] `docs/dev/release_and_data.md` and `docs/roadmap.md` updated; Phase 3's "Done when" checked.
- [x] Every older file, replay and the identity set unchanged; the full `ctest`.
- No replay: no play changes.

---

## M144: the Phase 3 fix-up: Titanicus mustered, a corrections table over BSData, the Ynnead Warlord by ids, unverified limits, 25.04's two halves (D-146)

**Scope:** the review's six items (`docs/dev/reviews/2026-12-07_phase3_review.md`, section 3), as the user answered
them on 2026-12-07.

In scope:
- Titanicus armies under Towering Example, and the Titans made playable: their footprints researched, `list_building`
  read, and their faction keyword taken from the catalogue's link.
- A sourced corrections table: Canis Rex as one model, the Captain with Jump Pack's chainsword, Prescient Flash's
  points, and three Upgrade tags.
- Devoted of Ynnead's Warlord checked by datasheet id.
- A non-blocking "legality unverified" flag for unknown category limits.
- 25.04's faction-keyword half documented and pinned by a test.

Not here:
- Sir Hekhtur's rule.
- Titanic Support (an IMPERIUM army's one Titanicus model).
- The Titanicus Traitoris keyword swap beyond the faction keyword.
- Any rule in play that reads faction keywords (all Phase 4).
- Reading the unknown limits.
- Hull rectangles (`TODO(hull-rectangle)`).
- The first real swap.

**Rules:** the app's 25.02 (the army faction), 25.03 (points), and 25.04 (detachments, units, the Warlord,
enhancements and Upgrades, "all restrictions").
- Towering Example comes from the faction pack. Its text is in the catalogues and in Wahapedia's export
  (`Abilities.csv`, 000008533).
- Titanicus Traitoris: Wahapedia `Abilities.csv` 000008535.
- 17.02 (FRAME: measured to the footprint), 24.35 (Super-Heavy Walker).
- Decisions: D-079, D-117, D-137-D-145, and D-146 (this one).

**Design** (D-146 has the details)
1. **The corrections table** (`tools/bsdata_corrections.json`, beside `hull_footprints.json`).
   - **Form.** Each correction has:
     - `id`: the BSData id it is keyed to;
     - `entry`: a readable name;
     - `kind`, from a fixed vocabulary: `weapon_keywords`, `drop_model`, `enhancement_points`, `enhancement_upgrade`;
     - `expect`: BSData's value it replaces;
     - `value`;
     - `sources`: each a citation.
   - **When BSData has moved on.** If BSData no longer has `expect` (a later swap), the correction is **stale**. It is
     not applied, and it is reported. This means the table never silently overwrites a fixed or changed entry.
   - **Where it applies.** The fetch tool applies a correction where it reads that entry, so everything downstream
     follows: composition, `list_building`, reports and cross-checks.
   - **Reporting.** `datasheets.md`/`.json` and `roster_data.md`/`.json` gain a "Corrections over BSData" table
     (applied or stale, with sources). A swap's change list names the corrections that are stale at the new set.
   - **The entries:**
     - **Chainsword.** Profile `e6ea-f4d7-ac69-0368`: "Sustained Hits" becomes "Sustained Hits 1".
       Sources: Wahapedia `Datasheets_wargear.csv` 000000083; BSData's own comment "SusHit 1".
     - **Canis Rex.** `drop_model` on unit `55fb-9c91-1a4f-3037`, removing Sir Hekhtur `a41b-81a0-ca89-75c1` with his
       weapons. A unit left with one model type takes that model's categories as its keywords, as a one-model entry
       does: VEHICLE, WALKER, TITANIC, TOWERING. The result is 1 model at 415.
       Sources: Wahapedia `Datasheets_unit_composition.csv` and `Datasheets_models_cost.csv` 000001484.
     - **Prescient Flash.** 20 becomes 25.
       Sources: Wahapedia `Enhancements.csv`; the Munitorum Field Manual v1.6 through a third-party transcription
       (unverified).
     - **Memento Moritoi, Augury Uplink and Hagiomnifex.** Each becomes an Upgrade. Their `max` stays as BSData has it:
       1, 1 and 3; "one per army" is already the `max` of 1.
       Sources: as Prescient Flash's.
     - **Stormlance Task Force** stays at 1 DP, with no correction. Wahapedia's latest export, gdmissions and BSData
       agree.
2. **Titanicus mustered (Towering Example)**
   - **Fetch tool, the rule.** A faction catalogue's own rules are written as `"army_rules"` (`{name, id, text}`,
     display only). One whose text is exactly Towering Example's sentence form, with a keyword `K`, is also typed as
     `"muster_rules": [{"rule": "Towering Example", "army_faction": K, "no_detachments": true,
     "warlord_without_character": true, "disposition": "take_and_hold"}]`. Any other form stays display-only and is
     never guessed (the pattern of D-144's Feel No Pain naming).
   - **Fetch tool, the keywords.** A catalogue's datasheet record gains `"faction_keywords"` when its own entry link
     adds faction keywords the file lacks: the four Titans per catalogue, the IMPERIUM variant in Imperium catalogues
     and the CHAOS one in Chaos catalogues. The datasheet file stays one file (D-137).
   - **Core: the keywords.** `offered_faction_keywords(catalogue, path)` is the file's keywords plus the link's. It is
     read by `derive`, the Warlord check, random rosters and the builder's views. The army faction keywords gain each
     muster rule's `army_faction`.
   - **Core: the checks.** With a muster rule whose `army_faction` is the roster's:
     - 25.04's "no detachment" problem is not raised. A detachment that is listed is a problem: "the Select Detachment
       Rules step is ignored".
     - The Warlord may be any model of a unit with that faction keyword, CHARACTER or not.
     - `available_dispositions` gives Take and Hold.
     - No enhancement can be taken, because there is no detachment.
     - `unmusterable_reason` no longer names the Titanicus catalogues.
   - **Fetch tool, the Titans' list data.** A weapon group "min N, max N" (N > 1) is read as N slots with the group's
     options and its per-option limits. This is generic: it also applies to the other 13 datasheets with that shape,
     each re-checked in the report.
   - **Footprints.** The Titans' footprints are researched online, each with a citable source and `"spot_check": true`
     in `hull_footprints.json`.
     **Checkpoint:** if no citable length and width is found for a Titan, I stop and ask the user before writing any
     number. Without a footprint that Titan stays unloadable, and Titanicus stays undrawable with that reason.
   - **Where Titanicus can be drawn.** Only at Strike Force, with a Warhound as Warlord: no Titan fits 1,000 points
     (`undrawable_reason` says so at Incursion).
   - **What stays out.** In-game unit faction keywords for Titans are not set (no rule in play reads them before
     Phase 4).
3. **Ynnead by ids.**
   - **Fetch tool.** It reads an error's conditions: when every condition is "fewer than 1 selection" of a Warlord
     entry under a datasheet, the error gets `"warlord_in": [datasheet ids]`. The text is kept for display.
   - **Core.** `DetachmentError::warlord_in` (written only when set). The check is met when the Warlord's unit's
     catalogue datasheet id is in the list. An error on a detachment without `warlord_in` is always a problem while
     that detachment is chosen.
   - **What goes.** The substring match is removed, in muster and in random rosters (`warlord_texts`).
4. **Legality unverified.**
   - **Core.** `unverified_limits(list, faction, resolve)` (`core/data/muster.hpp`) returns one note per unknown
     category limit that covers a unit of the list: "25.04 (D-146): legality unverified: BSData's '<category>' limit
     depends on the army's other units (D-139); its N units here aren't checked". It is not an `ArmyProblem` in
     `army_problems`, so it never blocks.
   - **Builder.** An amber "Legality unverified (hover)" line under the problems; Start stays enabled.
   - **Import.** The builder's import report and the arena's `--army-a` print it.
   - **Random rosters and the soak.** Random rosters draw allies as before. Each soak row prints "unverified: N
     (first)". The arena's roster battles print the count.
5. **25.04's two halves.**
   - The unit check's reason cites both halves: the catalogue's offer is "units with your faction keyword and units
     available", minus BSData's restrictions (D-146).
   - A test pins the finding over every catalogue: every datasheet with an army faction keyword that the catalogue
     doesn't offer is either another chapter's, or carries only a secondary army faction keyword.
   - No unit becomes legal or illegal.

**Acceptance**
- [x] `D146_Corrections` (`tools/test_fetch_bsdata.py`):
  - each kind applied on synthetic nodes;
  - a stale correction is not applied and is reported;
  - the shipped table's every entry cites a source and matches its `expect` at the pin.
- [x] `D146_Corrections` (C++): on the data,
  - Canis Rex is 1 model at 415 with VEHICLE, WALKER, TITANIC and TOWERING, and loads;
  - the chainsword is [SUSTAINED HITS 1] and selectable;
  - Prescient Flash is 25;
  - Memento Moritoi can go on a Custodes Dreadnought as an Upgrade (max 1);
  - Hagiomnifex is an Upgrade up to 3.
  The points cross-check shows 0 differences; refused profiles go from 14 to 13; the Upgrade count goes from 170 to
  173.
- [x] `R25_04_ToweringExample`, for each Titanicus catalogue:
  - legal: a Titan Warlord without CHARACTER, no detachment, Take and Hold;
  - refused: a listed detachment, a non-Titanicus Warlord, another disposition, an enhancement, and a Reaver over
    Strike Force's points;
  - its army faction keyword comes from the muster rule.
- [x] `D146_Titans`:
  - every Titan with a sourced footprint loads and has `list_building`;
  - a Warhound unit is built and starts a game;
  - `D144_RandomRoster` draws a legal Titanicus roster at Strike Force, and reports why not at Incursion.
  This replaces M138's "Titanicus has no army faction keyword" test and M142's two "not musterable" tests, whose
  premise this milestone removes.
- [x] `D146_YnneadWarlord`: Yvraine or the Yncarne as Warlord is met by id; another Aeldari character is refused; a
  renamed datasheet still matches by id; the random roster picks by id.
- [x] `D146_Unverified`:
  - a list with an Assassin in a Space Marines army gets one note and no problem;
  - the builder shows it and still starts;
  - the soak row carries it;
  - a list with no covered unit gets none.
- [x] `R25_04_FactionKeywordHalf`: the pinned finding over every catalogue.
- [x] The tool's other tests, and `D137_Datasheets` / `D139_RosterData` against the regenerated reports; the counts
  before and after are recorded in D-146.
- [x] The soak at Strike Force (`--soak 1 --games 3`): every faction drawn is clean, Titanicus included once a Warhound
  loads. Results are in D-146.
- [x] Every older file and replay unchanged. The identity set is identical with `--per-game`: its ten datasheets and
  the stock lists don't change. Then the full `ctest`.
- [x] Docs:
  - `CLAUDE.md` (the summary, the layout's `tools/bsdata_corrections.json`);
  - `docs/dev/release_and_data.md` (corrections and swaps);
  - `PLAN.md`'s "Open for the user", with the items done struck out;
  - the roadmap's answer 21 marked done.
- No replay: no stock list or scenario changes play.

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
