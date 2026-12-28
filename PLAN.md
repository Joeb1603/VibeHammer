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

V1 (M0–M13) and the post-V1 milestones M14–M156 are done; Phase 1 of the roadmap ended with M117, Phase 2 with M134, Phase 3 with M144, and M145 began Phase 4. Their full text
(prompts, acceptance checks, results and open items) is in `docs/plan_archive.md`, with the Phase 1, Phase 2 and Phase 3 batch lists; read a section there only when the current milestone needs it. Still open from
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
| M135 | Bulk datasheets and the coverage report (open items) |
| M136 | The fetch tool's datasheet gaps (open items) |
| M137 | The roster data (open items) |
| M138 | The roster data in core (open items) |
| M139 | Muster Armies (25.01-25.04) as validation (open items) |
| M140 | The army builder for every faction (open items) |
| M141 | Importing a New Recruit roster (open items) |
| M142 | The bot musters any army (open items) |
| M143 | Data updates: the swap-in tool and the drift report (open items) |
| M144 | The Phase 3 fix-up: Titanicus mustered, a corrections table over BSData, the Ynnead Warlord by ids, unverified limits, 25.04's two halves (open items) |
| M145 | The effect layer's design, one modifier pipeline and the rules inventory (open items) |
| M146 | The record kernel and passive effects (open items) |
| M147 | Re-rolls and roll changes (open items) |
| M148 | Triggered effects (open items) |
| M149 | Faction stratagems as data (open items) |
| M150 | Out of sequence, and eligibility (open items) |
| M151 | The long tail, and the stock lists complete (open items) |
| M152 | Muster rules: the allies rules, BSData's caps on the army's units, the enhancements' bearers (open items) |
| M153 | The client for army rules (open items) |
| M154 | The bot for army rules (open items) |

---

## Phase 4 of the roadmap: the batch (M145 onwards)

The roadmap's Phase 4 (`docs/roadmap.md`) turns army rules into data. For every faction it covers:
- datasheet abilities: a datasheet's own, its faction abilities (army rules) and its wargear abilities;
- detachment rules and enhancements;
- stratagems;
- the muster rules Phase 3 left: Titanic Support, the allies' conditions, and the enhancements BSData gives no bearer.

The plan is the roadmap's effect layer. A rule is a data record built from a few blocks that the engine implements
once. A rule that no block fits (the long tail) is a small hand-written rule behind the same interface. This first
batch, 4.1, builds the layer through the stock lists' own rules and ends with a review that plans batch 4.2. Planned
with the user on 2026-12-08.

Its rules are the PDF's 22.01–22.04 (aura, faction, psychic and wargear abilities) and 15.01 (stratagems). With them
come the app's rules on how rules combine (`docs/gdmissions/core_rules/`, cited through D-093):
- 01.02.02 Persisting Rules Effects and 01.02.03 Revived and Adding Models to a Unit;
- 01.03.01 Player's Rules and 01.03.02 Rules Sequencing;
- 01.05.02 Re-rolls, 01.05.08 Treated As, Set To, and 01.06.01 Leadership Test;
- 02.02.01 Modifiers (their order and limits), 02.02.02 Ignore Modifiers, 02.02.04 Healing, 02.03.01 Rules With
  Multiple Conditions, 02.05.01 Keywords in Units and 02.06.01 Bearer;
- 05.04.02 Modifying Damage, 05.04.04 Destroyed ("destroyed by you") and 05.04.05 Fight On Death;
- 15.01.01–15.01.03: CP costs, "affected by" and "your unit".

D-011 (Modifying Dice Rolls and Re-rolls) stands: 02.02.01 agrees with it and adds the limits on characteristics.

**The user's answers (2026-12-08).**
- **Faction order (the roadmap's question 5):**
  1. Chaos Space Marines and Tyranids;
  2. Space Marines, with the chapters;
  3. Necrons;
  4. Astra Militarum;
  5. the Knights (Imperial and Chaos).

  The factions after the Knights are ordered at a later review.
- **Batch 4.1 is M145–M155.**
  - It builds the effect layer through the stock lists' own rules: Heretic Astartes with Veterans of the Long War and
    Cabal of Chaos, and Tyranids with Invasion Fleet.
  - It ends with a review, which plans the rest of Chaos Space Marines and Tyranids.
- **Records are written by hand for now.** The review measures how many rules a sentence-form reader would draft. It
  proposes a drafting tool only if that pays off.
- **Enhancement bearers: corrected from Wahapedia.**
  - BSData names no bearer for 116 enhancements. Each is corrected from Wahapedia's "X only" line, as a new kind of
    correction in `tools/bsdata_corrections.json` that cites its row. This is done with the muster rules in M152.
  - BSData's other bearers are cross-checked against Wahapedia, and the differences are listed.
  - This answers D-146 section 8: Sanctified in Slaughter is "TERMINATOR SQUAD unit only", so it can't go on a
    Warhound.
- **Batch mode after M145, like Phases 1–3.** M145 runs in plan mode. After it, each milestone starts without asking.
  A rule the text leaves open is decided conservatively and marked "own decision" in that milestone's decision file.
  Everything else in `CLAUDE.md` holds.

**Own decisions made while planning** (M145's decision file, D-147, lists them for review):
- **Army rules are opt-in per game.** They are turned on by `"army_rules": true` on a scenario or a custom battle, or
  by `--army-rules 1` in the arena.
  - With them off, a game plays exactly as it does today. That covers every older file, replay and save, the identity
    set, and the arena's defaults.
  - The builder's new battles turn them on, with the pre-game notice.
- **Records are our own structure.**
  - A record lives in `data/rules/`. It holds names, numbers, keywords and conditions, never a rule's prose, as the
    mission cards do (D-125).
  - The client words a rule from its record's structure (D-135). BSData's text is still shown as it is.
- **A record names its source and the hash of that source's text:**
  - a shared rule (an army rule) by its name;
  - a datasheet's own or wargear ability by the datasheet's BSData id and the ability's name;
  - a detachment rule or an enhancement by its BSData id;
  - a stratagem by Wahapedia's id.

  A record whose source text has changed (a swap, M143) is stale. It is not applied, and the coverage report lists it,
  as it does a stale correction (D-146).
- **A rule is applied whole or not at all.** A rule with a clause that no block covers gets no record: it is long
  tail, and the notice lists it as not applied. No rule is ever half applied.
- **Which text a record follows.**
  - BSData's, for everything BSData has: abilities, army rules, detachment rules and enhancements.
  - Wahapedia's, for stratagems, which BSData lacks.
  - Where the two disagree, the record follows its source and the report lists the difference. A correction is made
    only with sources (the roadmap's answer 20).
- **The bot declines optional uses and faction stratagems until M154** (M154's chooser plays them, D-156). Mandatory
  effects apply to its units as to anyone's.
- **Sir Hekhtur comes back with the Imperial Knights,** in a later batch.
  - A correction gives him a datasheet of his own (Wahapedia 000002770, a 25 mm base).
  - His rule is a long-tail rule: he makes an emergency disembark (18) when Canis Rex is destroyed, and the unit is not
    destroyed until he is.
- **Networking (the roadmap's question 6) is not in this batch.**

**What the data holds** (the surveys of 2026-12-08):
- **Rules to cover:** about 5,000 texts, some of them copies of core rules.
  - Datasheet abilities: 1,867 distinct texts (1,465 names) on the 1,086 datasheets. Another 479 sit on model and
    wargear entries (`entry_abilities`, on 288 datasheets).
  - 140 shared rules linked from the datasheets beside the core abilities: army rules and the like. For example,
    Combat Doctrines is on 161 datasheets, Battle Focus on 72, Synapse on 59 and Dark Pacts on 57.
  - 256 detachments, with 310 rule entries. Some repeat a core rule's text, as Invasion Fleet's "Lethal Hits" does.
  - 806 enhancements, 85 of them Upgrades.
  - About 1,450 faction stratagems, found only in Wahapedia's export.
- **The stock lists** (`data/armies/`: Heretic Astartes with Veterans of the Long War and Cabal of Chaos, and Tyranids
  with Invasion Fleet) hold about 60 rules:
  - Dark Pacts, Lord of Chaos, Synapse, Shadow in the Warp and Will of the Hive Mind;
  - the ten datasheets' own and wargear abilities;
  - three detachment rules, ten enhancements and 15 stratagems (Wahapedia's for the three detachments: M145's survey,
    D-147).

  Between them they need every kind of block: modifiers, granted abilities, auras, while-leading effects, re-rolls,
  selections and choices, once-per limits, durations, Leadership tests and mortal wounds, CP costs, reactive moves,
  eligibility, healing and returning models, and fighting on death.
- **The engine today** (M145 starts here):
  - No single place collects modifiers. Hit and wound modifiers are summed into `AttackProfile` by four functions
    (`rules/attacks.cpp`, `rules/shooting.cpp`), and `batch_context` re-derives [HEAVY] and the charge from the totals.
  - S, AP, D, A, T, Sv, InSv, Ld, OC and M are read raw. About 30 raw `has<T>()` reads of a weapon's abilities would
    miss a granted ability.
  - Stratagems are a closed enum of ten, and their windows open at fixed call sites.
  - There is no aura query. The only general lifetime is the mission tags' (`TagLifetime`).
  - The bot re-derives cover, 10.06, 17.03, [TWIN-LINKED], Feel No Pain and the move allowances itself. It keys its odds
    cache on a hand-written tuple of profile fields.
  - There is no pre-game notice, and the datasheet window's "shown only: not applied yet" label is out of date.
  - Every datasheet of the identity set has an army rule (Dark Pacts, Synapse or Combat Doctrines), which is why army
    rules need an off switch.
- **The muster leftovers:**
  - Each of BSData's 116 bearer-less enhancements (20 of them Upgrades) has a Wahapedia "X only" line. 112 match by
    name and 4 by D-139's close names: The Sixty-sixth Seal, Trivärg Cyber Implant, Phasal Subjugator (Aura) and
    Relocational Optimiser.
  - The 101 category limits marked unknown are all caps on allies: Freeblades and Dreadblades (Wahapedia 000008461 and
    000008514), Assigned Agents, and the daemons' caps.
  - Titanic Support's cap of one Titan is read in every Imperium and Chaos catalogue, but its condition is not. That
    condition is Wahapedia 000008534, "If every model in your army has the IMPERIUM keyword". The Chaos catalogues'
    version is M152's to source.

**The batch, in order.** Each milestone gets:
- its full section here when it starts (scope, rules, design, acceptance);
- a decision file (D-147 onwards);
- tests named after its rules:
  - `R22_0N_*` for 22.01–22.04, each of which leaves `D119_Coverage`'s exemptions in the milestone that applies it;
  - the app rules' numbers;
  - each record's tests as `AR_<Rule>_*`, the way M123–M128 named the cards' rows `MC_<Card>_*`;
- a replay where play changes;
- the full `ctest` and the identity set;
- then a PR merged into `main`.

1. **M145: the effect layer's design, one modifier pipeline and the rules inventory** (max, plan mode). ✅ Done:
   `docs/plan_archive.md`, D-147.
2. **M146: the record kernel and passive effects** (xhigh). ✅ Done: `docs/plan_archive.md`, D-148.
3. **M147: re-rolls and roll changes** (xhigh). ✅ Done: `docs/plan_archive.md`, D-149.
4. **M148: triggered effects** (xhigh). ✅ Done: `docs/plan_archive.md`, D-150. (Healing and returning models moved
   to M149, Hyper Adaptations to M151: D-150 section 8.)
5. **M149: faction stratagems as data** (xhigh). ✅ Done: `docs/plan_archive.md`, D-151. (Predatory Imperative moved to
   M151 with Hyper Adaptations: it selects a second Hyper Adaptation; D-151 section 8.)
6. **M150: out of sequence, and eligibility** (xhigh). ✅ Done: `docs/plan_archive.md`, D-152. (Black Crusade moved to
   M151: D-152 section 8.)
7. **M151: the long tail, and the stock lists complete** (high). ✅ Done: `docs/plan_archive.md`, D-153.
8. **M152: muster rules** (high). ✅ Done: `docs/plan_archive.md`, D-154.
9. **M153: the client for army rules** (high). ✅ Done: `docs/plan_archive.md`, D-155.
10. **M154: the bot for army rules** (xhigh). ✅ Done: `docs/plan_archive.md`, D-156.
11. **M155: the review** (high). ✅ Review written (D-157, `docs/dev/reviews/2026-12-10_phase4_batch41_review.md`);
    batch 4.2 was planned with the user on 2026-12-14 (below).
    - The coverage table is regenerated, and the arena and the soak are run with army rules on, for every faction.
    - A review document goes in `docs/dev/reviews/`, like Phase 3's.
    - The sentence-form reader is measured (the user's answer above).
    - Batch 4.2 (the rest of Chaos Space Marines and Tyranids) is planned with the user.
    - Results: the coverage table regenerated unchanged since M151 (731 by the engine, 51 by records, 3 hand-written,
      9,691 not applied); both soaks (army rules off and on) clean for every faction, 216 games each, and the stock
      lists' Strike Force games with army rules on both ways finished clean (the review's section 2). The reader
      (`tools/measure_sentence_forms.py`, run by no test) drafts 42 of the 44 stock rules whole (the other two are
      hand-written), but only 63 (16%) of the two factions' 399 rules left and 545 (14.5%) of every faction's 3,759, and
      5 of 24 hand-checked drafts were wrong: no drafting tool now; the reader stays as triage (sorting the rules by the
      block each is missing). The review proposes batch 4.2 (13 milestones, M156-M168, block first) and asks eleven
      questions (its section 8).

**Done when** (batch 4.1):
- every rule of the four stock lists is applied, by a record or a hand-written rule, and tested;
- with army rules on, a bot-against-bot game with each of the three detachments runs to the end, and the soak stays
  legal for every faction;
- the coverage table is generated;
- Titanic Support, the allies' conditions, the unknown limits and the 116 bearers are read;
- the review has planned batch 4.2.

The roadmap's "a faction is done when" still decides when each faction is done: its datasheets, army rule,
detachments, enhancements and stratagems are all covered, and a game with each detachment runs to the end.

The order may change when a milestone finds a dependency. If it does, say so in the milestone's section.

Open for the user:
- each decision file's "own decision" marks (M145's design was approved: D-147);
- ~~22.05 Plunging Fire's TOWERING clause~~: answered, in M146 (D-147 section 13);
- the manual mouse check of M145: start a custom battle and read the pre-game notice; open a datasheet and read the
  labels;
- the manual mouse check of M146: start a Strike Force custom battle with army rules on (Tyranids), read the notice
  (Synapse, Onslaught and Guardian Organism no longer listed) and a battle-shock card in Synapse range (three dice);
- D-148's own decisions (section 9), above all: Synapse's 3D6 pulled into M146, Warmaster's Gift waiting for M148,
  Plunging Fire's TOWERING clause on with army rules off (54 TOWERING datasheets, none in the stock lists);
- the manual mouse check of M147: a Strike Force custom battle with army rules on, the Legionaries fighting with a
  wound roll of 1 (the re-roll's card and its Roll button), and a Hive Tyrant with Perfectly Adapted advancing (the
  window's "Perfectly Adapted: re-roll die 1" button);
- D-149's own decisions (section 9), above all: a mandatory re-roll as the roller's own RollDice, optional ones in the
  window just after the roll, Veterans of the Long War's "instead", a save roll "made for the bearer" only when its
  model alone takes the saves, Mark of Legend applied in M147, and `auto_decline` declining the rules' options too;
- the manual mouse check of M148: a Strike Force custom battle with army rules on, a Legionaries unit selected to shoot
  (the "Use Dark Pacts?" window, its Leadership test card, the choice's two buttons), the Focus of Hatred selection at
  the start of the Command phase, and Shadow in the Warp's window in a Command phase;
- D-150's own decisions (section 11), above all: a player's mandatory rules before their optional window, a rule's own
  tests opening no Command Re-roll or Insane Bravery window, Resilient Organism's D set to 0 as final over D-148's floor
  (app 02.02.01), Shadow in the Warp in 08.04 after the battle-shock step, CP gained uncapped, healing moved to M149 and
  Hyper Adaptations to M151;
- the manual mouse check of M149: a Strike Force custom battle with army rules on: the Shoot step's "LET THE GALAXY
  BURN" button (its card on hover), the "Use ENDLESS SWARM?" window in the Tyranids' Command phase with Termagants
  below half strength (the D3+3 card, then each "set up model N" button and "return no more models"), a "Use RAPID
  REGENERATION?" window when the Termagants are shot, and a discounted button ("(0 CP, Will of the Hive Mind)");
- D-151's own decisions (section 11), above all: a faction stratagem's id from its record's index, a unit's declared
  attacks waiting in a `targets_selected` window, Adrenal Surge at the start of the Fight phase, 15.01.01's changes
  once per battle round for the army and on core stratagems too, CHARACTER models neither revived nor returned, D3+3
  per Endless Swarm target, and Predatory Imperative moved to M151;
- the manual mouse check of M150: a Strike Force custom battle with army rules on: the "Use Skulking Horrors?" window
  when a Chaos Space Marines unit ends a move within 8" of the Termagants (its D6 card, then the move of up to that many
  inches), the "MILLENNIA OF EXPERIENCE" button after a Tyranids unit's move, "BRINGERS OF DESPAIR" at the start of the
  Fight phase, "OVERRUN" at the Consolidate step and its "Normal move instead of consolidating" button, and Alien
  Cunning's redeploy buttons after deployment (a Hive Tyrant with the enhancement);
- D-152's own decisions (section 11), above all: `ends_move` only for the Movement phase's moves and set-ups, a rule's
  move firing no `ends_move` (app 07.02.01), a failed rule move kept with its distance, app 09.05.01's count kept only
  with records in play, Overrun's "end within Engagement Range" checked for moves of more than 3", the Charge roll's
  +1 capped at 12, Bringers of Despair at the start of the Fight phase, the redeploy order (the Attacker first) and
  Black Crusade moved to M151;
- the manual mouse check of M151: a Strike Force custom battle with army rules on: the Hyper Adaptations choice at the
  start of the first battle round (three named buttons), "BLACK CRUSADE" at the start of the Chaos Space Marines'
  Movement phase (then a Legionaries unit shooting after it Advanced), "PREDATORY IMPERATIVE" in the Tyranids' Command
  phase (the round-1 option has no button), and "DEATH FRENZY" when Termagants are attacked in the Fight phase (the
  fight on death roll's card, then the forced fight);
- D-153's own decisions (section 11), above all: Black Crusade at the start of the Movement phase with its count
  checked per batch, Hive Predators' pool by roll order and resolved first, one Predatory Imperative choice for both
  units, Death Frenzy's D6 after the attacks with the model out of play until its 4+ and its unit's fight forced, and
  a bare "Sustained Hits" detachment text counted as the engine's;
- D-154's own decisions (section 4), above all: the allies rules typed from Wahapedia's text, "every model" read per
  unit from the datasheet's and the link's keywords, "either ... or" counted in models, two problems where BSData's cap
  and the allies rule agree, and random rosters' draws kept where nothing new refuses them;
- ~~BSData's data the allies rules expose (D-154 section 4)~~: corrected in M157 (D-163 section 6, answer 10); the
  Traitor Enforcer's faction keyword (HERETIC ASTARTES, on its model entries) stays unread, listed in D-163;
- the bearers' cross-check (`docs/dev/coverage/roster_data.md`, "Enhancement bearers"): 69 differences listed (most a
  chapter's or a Legion's restriction Wahapedia states elsewhere, the Crucible units, Grav-assault Transport), none
  applied;
- the manual mouse check of M153 on Windows: a Strike Force custom battle with army rules on: the pre-game notice; the
  cards window beside the "Use Dark Pacts?" window and its choice, beside "Use ENDLESS SWARM?" (Will of the Hive Mind's
  line) and at the Shoot step (LET THE GALAXY BURN); the sidebar's Stratagems panel for each side (usable now in green,
  why not in grey, a card on hover); a hit roll's card at the focus (Focus of Hatred's re-roll) and the Termagants'
  wound roll in Synapse range ("Synapse: S +1"), a battle-shock card in Synapse range ("3D6: need ..."); the shoot and
  fight menus' record lines; the Synapse ring round a Hive Tyrant (the "Aura" toggle, its tooltip naming the units in
  it, their marked models); a datasheet's "Army rules in effect now"; and with army rules off, none of these;
- D-155's own decisions (section 3), above all: only a record's modifiers get a line, a logged card naming a record
  only when it reproduces the batch's profile, core stratagems' cards in our own words, "usable now" as a legal
  action, and the cards window only for a human's decision;
- D-156's own decisions (section 7), above all: the chooser's horizon the phase (a rule paying off later is declined),
  a CP worth 0.05 unit shares and a once-per-battle use 0.05 more, positional answers (heals, returns, redeploys, rule
  moves, Overrun's Normal move) not weighed, the arithmetic's leftovers at the datasheets, and `stratagem_discounts` and
  `rule_choices` off (+0 each in 400 games);
- watching a bot game with army rules on in the client (optional; the bot is headless and its games are checked by the
  arena): Dark Pacts, Despoilers, Contemptuous Disregard, Rapid Regeneration and Endless Swarm taken by the bot;
- a pre-existing slip M153 leaves as it is (D-155 section 5): with army rules off, a loaded save's melee pre-roll card
  says "shooting" (the log is empty after a load); the fix changes the off view, so it waits for the user;
- carried from Phase 3 (`docs/plan_archive.md`, "Phase 3 of the roadmap: the batch"), still open:
  - the manual mouse checks of M140 and M141 on Windows;
  - a real New Recruit export checked against M141's import (D-143);
  - the spot-check of the researched hull footprints (M136) and of the Titans' (M144, D-146);
  - the corrections' sources (M144, D-146 section 1);
  - the Cybernetica Datasmith, Lemartes and the Primaris Psyker (each with an unreadable Feel No Pain), and the
    datasheets that don't load: each with its faction;
  - the 10 enhancements BSData ties to a datasheet or a selection (D-139, D-140): listed with their Wahapedia lines
    by M152's cross-check (D-154), still not offered by a detachment;
  - Pactbound Zealots' "same Mark of Chaos" pairings (D-139): batch 4.2;
  - the Windows workflow's first full run since PR #73: M145 makes one.
- ~~the batch 4.1 review's eleven questions~~: answered 2026-12-14 (batch 4.2 below); was (D-157;
  `docs/dev/reviews/2026-12-10_phase4_batch41_review.md` section 8):
  batch 4.2's scope (both factions, block first), the allied units' rules in the Chaos Space Marines catalogue, the
  datasheets that don't load, the sentence-form reader (kept as triage), Crucible content, the Marks of Chaos, the bot's
  turn horizon, the own decisions of D-147 to D-156, the two client slips that change the off view, BSData's keyword
  gaps, the matrix with army rules on (M154's army-rules identity set's matrix entry plays no army rule: the arena
  strips each stock list's roster; the pack's missing record attachments were fixed at the batch's end); the
  review's section 6 gathers the batch's manual mouse checks on Windows into one checklist;
- a window offering only a rule (Dark Pacts) has a decline button labelled "No stratagem" (noticed at M153; the
  review's question 9).

### Batch 4.2: the rest of Chaos Space Marines and Tyranids (M157 onwards)

Planned with the user on 2026-12-14 from the batch 4.1 review's proposal (D-157,
`docs/dev/reviews/2026-12-10_phase4_batch41_review.md` section 7). M156 went to the playtest's bot fix (D-162), so the
review's M156-M168 are renumbered from M157, and the user's answer to question 2 adds a milestone for the allied units.

**The user's answers to the review's eleven questions (2026-12-14).**
1. **Scope:** both factions in one batch, block first (the shared engine milestones, then the factions' records).
2. **Allied units:** in. The rules of the Chaos Daemons, Chaos Knights, Titans and Unaligned Forces units the Chaos Space
   Marines catalogue offers (155 distinct texts) are part of batch 4.2 (M167), not left to their own factions. This
   covers what those units bring into a Chaos Space Marines army (their datasheet and wargear abilities and the shared
   rules on them); their own factions' detachments, enhancements and stratagems stay with those factions.
3. **The datasheets that don't load:** sourced in batch 4.2. The hulls' footprints (Chaos Space Marines 6, Tyranids 3)
   from sourced sizes, for the user's spot-check (as M136 and M144), and the Norn Assimilator's [HARPOONED].
4. **The sentence-form reader:** kept as triage only (no drafting tool); re-run at the batch's review.
5. **Crucible content:** out, as Crusade content is (the Macro and Prime Organism [Crucible] stay unloaded and the
   Crucible rule not applied; the coverage report says why).
6. **The Marks of Chaos:** in (M162): the marks as list building, their keywords, Pactbound Zealots' rule and its
   "same Mark of Chaos" pairings (D-139), and the stratagems' "if your unit is a KHORNE unit" riders.
7. **The bot's turn horizon:** in (M169), then `stratagem_discounts` and `rule_choices` re-measured. The user's
   priority since the playtest holds: a bot that plays its army's rules and makes a fun game over a statistically
   stronger one (D-162).
8. **The own decisions of D-147 to D-156:** accepted; the shortlist stays open under "Open for the user".
9. **The two client slips:** both fixed in M169 (a window offering only rules declines with a plain label, not "No
   stratagem"; a loaded save's melee pre-roll card says "fight", not "shooting", with army rules off too). The off view
   changes by those words only.
10. **BSData's keyword gaps:** corrected through `tools/bsdata_corrections.json` with Wahapedia's keywords as the source
    (M157): Library - Titans for Emperor's Children, Mephiston and Kaius Konorius (IMPERIUM), Traitor Enforcer and Chaos
    Cerastus Knight Acheron (CHAOS).
11. **The matrix with army rules on:** the arena keeps each stock list's army faction and detachments on the matrix,
    the pack's force disposition overriding the roster's (M157); the army-rules identity set's matrix entry is
    re-recorded.

The batch keeps 4.1's way of working: batch mode (each milestone starts without asking; a rule the text leaves open is
decided conservatively and marked "own decision" in its decision file, D-163 onwards), records written by hand, each
milestone with its full section here when it starts, tests (`AR_<Rule>_*` for records), a replay where play changes,
the full `ctest` and both identity sets, and a PR merged into `main` after Codex's review.

1. **M157: the survey and the design of batch 4.2** (xhigh, plan mode). ✅ Done: D-163; the design approved by the user
   on 2026-12-14 ("Approve as proposed").
   - Every rule left (the two factions' 399 and the allied units' 155) classified by block, case and milestone (the
     reader's triage checked by hand); the new block cases' vocabulary fixed (conditions, `who`, durations, triggers,
     permissions); the long tail named. With it, two small changes the review placed first: the keyword corrections
     (answer 10) and the matrix keeping the stock lists' rosters (answer 11).
   - Acceptance: the survey in `docs/dev/coverage/batch42_survey.{md,json}`, a row per text with its cases and record
     milestone, `D163_Survey` checking every rule not applied in the two catalogues has one; the vocabulary in D-163
     section 2; the corrections through `tools/bsdata_corrections.json` with the fetch tool's tests (`D163_Corrections`)
     and the data regenerated; the matrix's stock rosters with army rules on (`D163_Matrix`), the identity set unchanged
     and `ar_matrix` re-recorded; the full `ctest`.
   - Results: 549 texts (594 source keys): 133 need no new case; texts needing each engine milestone's cases M158 176,
     M159 137, M160 60, M161 110; records by milestone M162 68, M163 85, M164 84, M165 82, M166 64, M167 134, M168 22,
     none 10 (9 allied rules not in play in a Chaos Space Marines army, and Crucible). 55 cases for M158-M161 and a
     record-format change (one record for a text on several datasheets). Two correction kinds (`datasheet_keywords`,
     `hidden_for_catalogues`) and 12 corrections: IMPERIUM for Mephiston and Kaius Konorius (Wahapedia lacks it for
     him too: corrected on his sibling datasheets, the user's approval), CHAOS, INFANTRY and GRENADES for the Traitor
     Enforcer (BSData has them on its model entries only), CHAOS for the Chaos Acheron, and Emperor's Children added to
     Library - Titans' eight hidden modifiers. The identity set (the thirteen runs at 40 games, the matrix at 75)
     and the army-rules runs (the stock lists and random armies, 40 games each) identical, line for line, to the M156
     binary (835 of 835 games); `ar_matrix` with the stock rosters: 75 finished, A 13 B 61, 1 draw, 0 problems, p95
     56.4 ms (35.5 before: the detachment rules now play), max 1343 ms.
   - Found and decided with the user: 31 datasheets of the two factions load without list building (M164 and M166 add a
     fetch-tool pass); The Warmaster's and Shadow Form's options come from Wahapedia's rows (BSData has none); the 9
     not-in-play rules get their own status in M167.
2. **M158: conditions, subjects and durations** (xhigh). ✅ Done: D-164. Unit and target conditions (below Starting or
   Half-strength, battle-shocked, wounded, this turn's moves, objective range, zones, the unit's own keywords), an
   effect on a selected friendly or enemy unit, the missing durations (until the start of your next turn or of a named
   phase).
   - The cases: D-163's C1-C10, W1-W3, D1, F1 and F2's "each option once" (D-164): the unit's state as parts of a unit
     filter (strength, Battle-shocked, this turn's moves and set-ups, this phase's targeting, objective range and
     control, the opponent's zone, the edges, other units near, another rule's aura, the make-up, one of several), the
     attack's own conditions (a Psychic Attack, the closest target, a hidden target, S greater than T; the attacking
     unit's state, `"against"` too), an effect's `"while"` and `"models"`, an aura's `"models"`, a step's `"if"` and
     `"unless"`, `"who": "selected"`, Battle-shock and Leadership test modifiers (an enemy aura's too), a roll step's
     own modifiers, the five new lifetimes and "until this unit has shot", a choice's options once each, and one record
     for several datasheets (`"datasheets"`). The few cases that are a filter part or step of the same forms and that only a
     later milestone's records use wait for them (D-164 section 8).
   - Acceptance: the record format reads and refuses each case with its reason (the test records written back exactly);
     each case read where its blocks are (the characteristics, the attacks, the tests, the triggered rules' steps and
     entries) and each lifetime played out, in `tests/m158_conditions_test.cpp` on test-only records
     (`tests/data/rules/d164_*.json`); the new state (`deep_struck`, `targeted`, `armed`, a use's `option`, a roll's
     `modifier`) written only when set; with army rules off every game byte for byte as before (the identity set), the
     stock records unchanged (no stock record uses a new case yet, so the army-rules runs are unchanged too); the full
     `ctest`.
   - Results: 57 tests in `tests/m158_conditions_test.cpp` and 7 test-only records; the full `ctest` (core 2,198,
     client 632, bot 459). The identity set (the thirteen runs at 40 games, the matrix at 75; army rules off)
     identical, line for line, to the M157 binary (595 of 595 games); `ar_matrix` (75) identical too. The six other
     army-rules runs (40 games each, 240) play identically (every game's actions and trace), and the final state
     differs in 77 of them: those a wipe-out ended in the middle of a phase, where the new
     `UnitPhaseFlags::targeted` (recorded with records in play, cleared when the phase ends) is still set. Codex's
     review took twelve rounds (26 findings, each fixed with a test; D-164 notes the decisions they settled).
3. **M159: triggers** (xhigh). ✅ Done: D-165. Has fought, destroyed by this unit and this unit's models destroyed, set
   up, a Charge move's end, Advance and Fall Back, a charge declared, 08.03's Battle-shock step, the Reinforcements step,
   a test taken.
   - The cases: D-163's T1-T13 and K1-K6, and D-164 section 8's items (D-165): the triggers `has_fought` (with "if those
     attacks destroyed ..."), `destroys_unit` / `destroys_model` (a victim of keywords), `model_destroyed`, `destroyed`
     measured to the last model, `set_up` (reserves, Deep Strike, disembark), `declares_charge`, `ends_charge_move`,
     `selected_to_move`, `reinforcements_step`, `test_taken`, `targeted` and a rule's own test read by `rule_used`; the
     steps (dice pools, a roll, a test or mortal wounds for each unit of a filter, the heal forms, a test as a gate, a
     table whose rows are effects, ending Battle-shock, the units hit by [PSYCHIC] attacks); the blocks 08.03's step
     widened by an aura and the fight-on-death variants. The rows that need more than a trigger or a step wait for the
     milestone D-165 section 5 names (K5, the Dark Pact riders, saves failed, mortal wounds suffered, ...).
   - Acceptance: the record format reads and refuses each form with its reason (the test records written back exactly);
     each trigger fired at its moment and each step and block played, in `tests/m159_triggers_test.cpp` on test-only
     records (`tests/data/rules/d165_*.json`), and each worded by the client without raw JSON (`M159_Cards`); the new
     state (a triggered rule's `about`, the attacks' victims, a window's set-up and test, a resolution's test,
     `no_other_battle_shock_tests`) written only when set; with army rules off every game byte for byte as before (the
     identity set), the stock records unchanged; the full `ctest`.
   - Results: 36 tests in `tests/m159_triggers_test.cpp` on 28 test-only records, and `M159_Cards`; the full `ctest`
     (core 2,234, client 633, bot 459). M148's reader test refused a mortal_wounds step on a unit filter, which K2 now
     reads (each unit of the filter, played by `D165_RollEach`): that case is replaced by the filter's refusal measured
     from the trigger's unit. The identity set (the thirteen runs at 40 games, the matrix at 75; army rules off)
     identical, line for line, to the M158 binary (595 of 595 games), and the seven army-rules runs (40 games each, the
     matrix at 75: 315) identical too, state included. Own decisions found while testing are in D-165 (a rider of a
     rider triggers nothing, a pool names its units, a step on `"selected"` follows a select step). Codex's first review
     found five gaps, each fixed with a test: a test_taken rule read the unit before the test's Battle-shock, an army's
     rule ignored its trigger's conditions, a passive fight-on-death block was lost with the unit it was on, and a
     stratagem measured to a destroyed unit or a rule's move nested in another move are refused. Its second found three,
     each fixed with a test: a bearer's fight-on-death block is read for the dying model, a table of blocks is refused
     after a choice as before one, and a model_destroyed stratagem is not offered for the models of a unit the
     casualties destroy, as a rule is not resolved for them.
4. **M160: reserves, set-up and moves** (xhigh). ✅ Done: D-166. Into strategic reserves by a rule, set-up permissions and distances,
   moving through models and terrain, surge moves by a rule, dice distances, pile-in and consolidation distances.
   - The cases: D-163's R1-R3 and M1-M6, and D-165 section 5's "an enemy unit has shot" for a rule's surge move (D-166):
     a step that removes a unit into Strategic Reserves (20.02: a repositioned unit; its subject or its selected units);
     a set-up permission block (from the first battle round, the battle round one higher, Deep Strike's 8\" made less);
     a set-up denial block (enemy units set up from Reserves not within N\" of the rule's models); the Advance roll and
     the Charge roll modified (a Charge roll's modifier without a charge target too), their modifiers and M's ignored,
     and an Advance with no roll and +N\" to M instead; moving through models and terrain features (by move type, a
     model filter, every feature or those N\" or less in height, taller ones with a D6 after the move, Desperate
     Escape's hazard rolls passed); a surge move by a rule (D6\", D6+2\" or N\"; a model destroyed or a wound lost by an
     enemy unit's shooting) through 21.02's machinery; a rule's move of D3+3\", of another distance for a unit of some
     keywords, a Fall Back move when its unit is engaged, and one ending as close as possible to the trigger's unit;
     pile-in and consolidation distances (set to N\", or N\" more); enemy units that Fall Back while engaged with the
     rule's unit forced into Desperate Escape (app 09.07.01) with modifiers to their hazard rolls, an enemy unit made to
     Remain Stationary instead of Falling Back on a roll, and no Advance started or ended within an aura's range. The
     rows that need more than these forms wait for the milestone D-166 names (a stratagem's target in Reserves and a
     set-up as its step, an arrival stopped on a roll, the Declare Battle Formations step's selections, Strategic
     Reserves not counted to 20.01's limit, a stratagem's surge move and the surge's re-roll and objective destination).
   - Acceptance: the record format reads and refuses each form with its reason (the test records written back
     exactly); each form played where the engine reads it (an ingress and a Deep Strike set-up, the Advance and Charge
     rolls and moves, Normal, Advance, Fall Back and charge moves through models and terrain, a surge move after an enemy
     unit has shot, a rule's moves, pile-in and consolidation moves, Fall Back moves and their Desperate Escape), passive
     and triggered, rule and stratagem, in `tests/m160_moves_test.cpp` on test-only records (`tests/data/rules/d166_*.json`),
     and each worded by the client without raw JSON (`M160_Cards`); the new state written only when set; with army rules
     off every game byte for byte as before (the identity set), the stock records unchanged; the full `ctest`.
   - Results: 37 tests in `tests/m160_moves_test.cpp` on 26 test-only records (24 rules, 2 stratagems), and
     `M160_Cards`; the full `ctest` (core 2,271, client 634, bot 459). M150's reader test refused a Charge roll's
     modifier without a charge target, which M1 now reads: that case is replaced by a charge target on an Advance roll.
     The identity set (the thirteen runs at 40 games, the matrix at 75; army rules off) identical, line for line, to
     the M159 binary (595 of 595 games), and the seven army-rules runs (40 games each, the matrix at 75: 315) identical
     too, state included. Testing found one gap, fixed: a rule's move with `"engaged": "fall_back"` was not offered
     while its unit was engaged (the offer read the Normal move's problem); `record_move_step_problem` reads the Fall
     Back move's for the offer, the step and a stratagem's target. Own decisions found while testing are in D-166 (a
     unit removed by `"selected"` is a friendly one; a record's hazard modifier counted once however many engaged units
     hold it). Codex's first review found four gaps, each fixed with a test: a charge move over a taller feature owed
     no D6, the turn flags a removed unit keeps outlived the turn in reserves, an action its unit was performing
     survived its removal (16.01), and a Deep Strike permission's round bonus opened a plain ingress. Its second found
     three, each fixed with a test: an Advance's "+N\" to M" is a modifier of M in 02.02.01's order (before a
     division), a rule waits for its Fall Back move as for its Normal move, and a unit is removed into reserves only by
     a rule triggered between units' activations (a selected_to_fight rule would have left its fight reading it).
5. **M161: grants, stratagems and objectives** (high). ✅ Done: D-167. Core and weapon abilities granted, invulnerable saves by attack
   type, cover removed, ineligibility, cost increases and core stratagems' uses changed, sticky objectives (14.03).
   - The cases: D-163's G1-G6, S1-S3 and O1, and what D-164 (a core ability granted while a condition holds), D-165
     (section 5: the Dark Pact riders, "a mortal wound suffered", a stratagem on a unit just destroyed) and D-166
     (section 2: a stratagem's target in Reserves and a set-up as its step) send here (D-167): core abilities granted
     (Lone Operative, Infiltrators, Scouts X", Deep Strike; an army's to the units of a filter; Lone Operative, Stealth
     and Fights First while a condition holds); weapon abilities granted ([PRECISION], [HAZARDOUS], [ANTI-X Y+],
     [INDIRECT FIRE], [PISTOL], [SUSTAINED HITS D3]) and the weapons of a name or without an ability; saves by attack
     type (an invulnerable save or Sv against ranged attacks, Feel No Pain against mortal wounds or Psychic Attacks) and
     the trigger "suffers mortal wounds"; cover removed, ineligibility to shoot or declare a charge, and "can only be
     selected as the target of a ranged attack if the attacking model is within N\""; values (D and OC halved, W, AP on a
     Critical Wound, a weapon by name, another rule's range); rules about rules (a rule lost; the Dark Pact riders: both
     options, a modifier of its test, its test re-rolled or passed, mortal wounds added); stratagem cost increases (the
     opponent's +1CP from an aura, a model's at two, three or four times the cost), core stratagems changed for a unit
     (their cost, "regardless of any other uses", Fire Overwatch's hits and its use forbidden, restrictions between
     stratagems), TARGET forms (up to N or one other, a unit in Reserves with a set-up as its step, more than N\" from
     enemy units, a unit just destroyed); an objective kept until the opponent's level of control is greater (14.03).
     A case no survey row can use as the text has it, or that needs an engine part beyond these, waits for the record
     milestone D-167 names.
   - Acceptance: the record format reads and refuses each form with its reason (the test records written back exactly);
     each form played where the engine reads it (the visibility and target checks, set-up and the pre-battle step,
     the attack sequence's abilities, saves and Feel No Pain, cover, 10.02 and 11.02, the characteristics, the
     triggered rules' steps, the stratagems' costs, limits and targets, objective control), passive and triggered, rule
     and stratagem, unit and bearer, in `tests/m161_grants_test.cpp` on test-only records (`tests/data/rules/d167_*.json`),
     and each worded by the client without raw JSON (`M161_Cards`); the new state written only when set; with army rules
     off every game byte for byte as before (the identity set), the stock records unchanged; the full `ctest`.
   - Results: 38 tests in `tests/m161_grants_test.cpp` on 32 test-only records (30 rules, 2 stratagems), and
     `M161_Cards`; the full `ctest` (3,400 tests: core 2,366 listed, client 647, bot 482; 3,406 after the reviews). Three older reader tests
     checked refusals M161 now reads (W added, [PRECISION] granted, Deep Strike and Feel No Pain while a condition
     holds); they check the forms still refused instead. The identity set (the thirteen runs at 40 games, the matrix at
     75; army rules off) identical, line for line, to the M160 binary (595 of 595 games), and the seven army-rules runs
     (40 games each, the matrix at 75: 315) identical too, state included (`ar_matrix` still `d15d3a672a7290bd`).
     Testing found three gaps, fixed: an AP-on-critical profile wrote `"critical_wound_ap": null` into every saved
     attack (now omitted when unset), a model without an invulnerable save could not gain one by a rule that sets it
     (D-167 section 3), and a core stratagem's name in a cost change was read through the enum's JSON conversion, which
     a translation unit without its declaration resolves as a number (now compared by `stratagem_key`). What waits is
     named in D-167 with its milestone (a stratagem at a multiple of its cost M167; a target in Reserves or just
     destroyed, "suffers mortal wounds" M165/M166).
     Codex's first review found five gaps, each fixed with a test: two cost increases on one use added 2CP (app
     02_datasheets caps a use at its own CP + 1 after all modifiers: `capped_stratagem_cost`, in the checks and the
     payment), the army's attachment of a lost rule was refused unless one loss covered the side (the losses are now
     united), a 2+ Fire Overwatch threshold read as an ordinary snap shot (now `AttackProfile::snap_hits_on`), a
     stratagem could not use `no_cover`, `ineligible` or `targetable_within`, and a stratagem's core ability granted
     while a condition holds was accepted and written unconditionally (now refused).
     Its second review found three, each fixed with a test: an opponent's increase without a limit spent a use and so
     held once a battle (a use is now spent only within a limit), the bot's odds read a halved random D (`D6/2`) as the
     whole die (`OddsCache::value_pmf` divides it, keyed by the divisor: `M161_Odds`), and "regardless" naming Command
     Re-roll, Insane Bravery or Explosives was accepted though only the reactions' once per phase reads it (now refused
     by the reader until a rule needs it).
6. **M162: the Marks of Chaos and the Chaos Space Marines' detachments, part 1** (high). ✅ Done: D-168. The marks
   (answer 6) with Pactbound Zealots, and the detachments Renegade Warband, Renegade Raiders, Dread Talons, Nightmare
   Hunt, Murdertalon Raiders and Devotees of Destruction: their rules, enhancements and stratagems (68 texts, D-163).
   - Acceptance: a record per text in `data/rules/chaos_chaos_space_marines/` with the vocabulary of D-164-D-167 (a text
     no block fits waits for M168, or the milestone D-166/D-167 names, or becomes a named hand-written block), each
     tested (`AR_<Rule>`) and worded by the client without raw JSON (`M162_Cards`); the Marks of Chaos as list building
     (the builder, the muster checks, random rosters, the importer); the coverage report regenerated; with army rules off
     every game byte for byte as before (the identity set); the bot measured with army rules on; the full `ctest`.
   - Results: 66 records (the Marks of Chaos, Pactbound Zealots and the six detachments; Eye of the Gods waits for
     M168, Screaming Descent for M165), each tested (`AR_<Rule>`, `D168_*`), worded by the client (`M162_Cards`) and
     counted in the coverage report (CSM: detachment rules 11 of 19, enhancements 30 of 62, stratagems 42 of 93; 117
     rules by records in all). A replay with a marked unit (`m162_marks_of_chaos.json`). The full `ctest`: 3,482 tests,
     3 failing from counts of before M162 (the shipped records, the replays with a stratagem, a Pactbound roster now
     needing a mark), updated. The identity set: the thirteen runs at 40 games and the matrix at 75 identical to the M161
     binary line for line (595 of 595), and the seven army-rules runs (315 games) too, the `state` hash included.
     The bot with army rules on (Release arena, each list against the stock Tyranid Strike Force list, 3 games with each
     side first; the stock CSM list for comparison): stock CSM won 1 of 6, Pactbound Zealots 4, Renegade Warband 3,
     Renegade Raiders 5, Dread Talons 4, Nightmare Hunt 4, Murdertalon Raiders 1, Devotees of Destruction 4; every game
     finished clean (no rejected, reverted or fallback action), decision p95 0.2-0.9 s (Dread Talons' the slowest), max
     13 s (Renegade Warband). The first run found two Renegade Raiders games stuck at the step cap: Opportunistic
     Raiders' Fall Back of a unit with nowhere to go was reset forever, so a rule's move committed with no model moved
     where staying put would not stand is now not made (D-168 section 5; `R09_05_NormalMoves`), and the bot commits it.
     Codex's first review found three gaps, each fixed with a test: `"passed": false` read any use (now a use not
     passed), Unfailingly Obdurate was offered only in the opponent's Fight phase (now either player's), and the builder
     kept marks with no detachment left to give them (now cleared).
7. **M163: the Chaos Space Marines' detachments, part 2** (high). ✅ Done: D-169. Deceptors, Fellhammer Siege-host,
   Chaos Cult, Soulforged Warpack, Creations of Bile, Huron's Marauders, Warpstrike Champions and Cult of the Arkifane
   (85 texts).
   - Acceptance: a record per text in `data/rules/chaos_chaos_space_marines/` with the vocabulary of D-164-D-168 (a text
     no block fits waits for M168, or the milestone D-166/D-167 names, or becomes a named hand-written block), each
     tested (`AR_<Rule>`) and worded by the client without raw JSON (`M163_Cards`); the coverage report regenerated;
     with army rules off every game byte for byte as before (the identity set); the bot measured with army rules on
     (each detachment against the stock Tyranid Strike Force list); a replay; the full `ctest`.
   - Results: 76 records (Crown of Worms waits for M164, To the Favoured the Spoils for M165, Creations of Bile's and
     Masters of Misdirection's rules and five stratagems for M168), each tested (`AR_<Rule>`, `D169_*`), worded by the
     client (`M163_Cards`; a rule card now words its effect's "while") and counted in the coverage report (193 rules by
     records in all). A replay with a Desperate Pact (`m163_chaos_cult.json`). The full `ctest`: 3,571 tests, 2 failing
     from counts of before M163 (the shipped records, the replays with a stratagem) and one reader case M163 now accepts
     (a keyword granted to the rule's unit), updated. The identity set: the thirteen runs at 40 games and the matrix at 75
     identical to the M162 binary line for line (595 of 595), and the seven army-rules runs (315 games) too, the `state`
     hash included (`ar_matrix` still `d15d3a672a7290bd`).
     The bot with army rules on (Release arena, each detachment's list (the stock CSM Strike Force list with its
     detachment, an enhancement and, for Chaos Cult, Soulforged Warpack, Huron's Marauders and Cult of the Arkifane,
     units its rules name) against the stock Tyranid Strike Force list, 3 games with each side first): Deceptors won 4 of
     6, Fellhammer Siege-host 3, Chaos Cult 1, Soulforged Warpack 2, Creations of Bile 4, Huron's Marauders 1, Warpstrike
     Champions 3, Cult of the Arkifane 2; every game finished clean (no rejected, reverted or fallback action), decision
     p95 0.26-0.72 s, max 9.7 s (Chaos Cult). The first run found Fellhammer's games throwing: the bot's hazard and
     mortal-wound sums kept a stratagem's Feel No Pain grant on the scratch copy they inflict wounds on, so core asked for
     a roll none gave; the copy now drops it (D-169 section 4, `M163_Odds`).
8. **M164: the Chaos Space Marines' datasheet abilities** (high). ✅ Done: D-170. And its 6 hull datasheets (sourced
   footprints, the user's spot-check); a fetch-tool pass so its 13 datasheets without list building get it (D-163
   section 3).
   - Acceptance: a record per text in `data/rules/chaos_chaos_space_marines/` with the vocabulary of D-164-D-169 (a text
     no block fits waits for M168, or the milestone D-166/D-167 names, or becomes a named hand-written block), each
     tested (`AR_<Rule>`) and worded by the client without raw JSON (`M164_Cards`); the coverage report regenerated;
     with army rules off every game byte for byte as before (the identity set); the bot measured with army rules on
     (against the stock Tyranid Strike Force list); a replay; the full `ctest`.
   - Results: 85 records (81 of the survey's rows, and four of the hull datasheets' abilities, which reach the inventory
     once their footprints load: Destructor, Annihilator, Malevolent Locus and Assault Ramp; the survey gained rows
     550-556 for them, Siege Shield, Malign Cover and Fortification waiting for M168), each tested (`AR_<Rule>`,
     `D170_*`) and worded by the client (`M164_Cards`); Brutal Example, Malign Sacrifice, Raider's Due, Mutated
     Bodyguard and Crown of Worms wait for M168. The forms they needed are D-170 section 2; a support unit now leads too
     (19.01: Master of Executions' Warp-sighted Butcher). Four hull footprints sourced for the user's spot-check (the
     Chaos Land Raider, both Predators and the Noctilith Crown; the Vindicator on the Rhino hull, own decision); the
     Lord of Skulls has no sourced width and stays unloadable. List building for Chaos Spawn, Obliterators and Chosen
     (and, by the same form, the Venatari and the Sanguinor); the other ten wait for M168 with their reasons. The
     coverage report: 312 rules by records, 988 datasheets load (972 before), 539 with list building (516). A replay
     with a Dark Pact then Unholy Bloodshed (`m164_unholy_bloodshed.json`). The full `ctest`: 3,651 tests, 9 failing
     on the first run (counts of before M164, a refusal's wording, the survey's rows, and arena tests run while a
     record was being edited), each fixed or re-run green. The identity set: the thirteen runs at 40 games and the
     matrix at 75 identical to the M163 binary line for line (595 of 595), and the seven army-rules runs (315 games)
     too, the `state` hash included (`ar_matrix` still `d15d3a672a7290bd`).
     The bot with army rules on (Release arena, the stock CSM Strike Force list with a Defiler, Possessed, Warp Talons,
     a Helbrute, Chaos Spawn, a Master of Executions, a Dark Apostle and a Sorcerer against the stock Tyranid Strike
     Force list, 3 games with each side first): won 3 of 6 (all three as the second player); every game finished clean
     (no rejected, reverted or fallback action), decision p95 0.46-0.50 s, max 3.5 s.
9. **M165: the Tyranids' detachments** (high). ✅ Done: D-171. The 9 left.
   - Acceptance: a record per text in `data/rules/tyranids/` (and the two Chaos Space Marines texts that waited for it,
     Screaming Descent and To the Favoured the Spoils) with the vocabulary of D-164-D-170 (a text no block fits waits
     for M168 or becomes a named hand-written block), each tested (`AR_<Rule>`) and worded by the client without raw
     JSON (`M165_Cards`); the coverage report regenerated; with army rules off every game byte for byte as before (the
     identity set); the bot measured with army rules on (the stock Tyranid Strike Force list against the stock CSM
     list); a replay; the full `ctest`.
   - Results: 65 records (65 of the survey's 82 M165 rows), each tested (`AR_<Rule>`, `D171_*`) and worded by the
     client (`M165_Cards`); 17 texts wait for M168 (D-171 section 1: Biophagic Flow, Regenerating Monstrosity, Null
     Nodules, Psychostatic Disruption, Hunting Grounds, Ablative Carapace, eight more stratagems and the three Muster
     Armies rules), and Screaming Descent and To the Favoured the Spoils wait too (a set-up anywhere, a TARGET by wounds
     lost). The forms they needed are D-171 section 2 (a Command phase rule for each unit of a filter, a TARGET in
     Strategic Reserves, up to N units of a kind or one other, the attacks' targets selected, a stratagem's "hit"
     selection, a block gated by a failed test, a stratagem's choice for one unit, another rule's aura range and a
     keyword for any lifetime from a stratagem, cover from a triggered effect, the inert hand-written
     `core_definition` and `rule_listed`). The client words a rule of the first battle round, [PSYCHIC] weapons, a
     critical hit of melee attacks and a trigger's unit. The coverage report: 375 rules by records (312 before), 8
     hand-written (6). A replay with Swarming Masses (`m165_swarming_masses.json`). The full `ctest`: 3,731 tests, 1
     failing on the first run (the count of shipped records), fixed and re-run green. The identity set: the thirteen
     runs at 40 games and the matrix at 75 (army rules off) identical to the M164 binary line for line
     (595 of 595 games), and the seven army-rules runs (315 games) too, the `state` hash included (`ar_matrix` still
     `d15d3a672a7290bd`).
     The bot with army rules on (Release arena, the stock CSM Strike Force list against the stock Tyranid Strike Force
     list in three of the new detachments, Crusher Stampede with Ominous Presence, Unending Swarm with Relentless Hunger
     and Synaptic Nexus with Synaptic Control, one game with each side first): the Tyranids won 4 of 6 (both games in
     Unending Swarm and in Synaptic Nexus, neither in Crusher Stampede); every game finished clean (no rejected,
     reverted or fallback action), decision p95 0.28-0.33 s, max 8.8 s.
10. **M166: the Tyranids' datasheet abilities and shared rules** (high). ✅ Done: D-172. The 3 hulls, and [HARPOONED];
    Crucible out (answer 5); a fetch-tool pass so its 18 datasheets without list building get it (D-163 section 3).
   - Acceptance: a record per text in `data/rules/tyranids/` with the vocabulary of D-164-D-171 (a text no block fits
     waits for M168 or becomes a named hand-written block), each tested (`AR_<Rule>`) and worded by the client without
     raw JSON (`M166_Cards`); [HARPOONED] applied; the three hulls' footprints sourced; list building for the Tyranid
     datasheets without it; the coverage report regenerated; with army rules off every game byte for byte as before (the
     identity set); the bot measured with army rules on (the stock Tyranid Strike Force list against the stock CSM
     list); a replay; the full `ctest`.
   - Results: 62 records in `data/rules/tyranids/` for the datasheets' and their wargear's abilities and the shared
     rules they name, each tested as `AR_<Rule>` (`tests/m166_records_test.cpp`) and worded by the client
     (`M166_Cards`); eight texts wait for M168 (Paroxysm, Floating Death, Aerial Seeding, Singular Purpose, Neurocytes,
     Protean Purpose, Swallow Whole, Terror from the Deep), the Crucible stays out. New forms: [HARPOONED], an army's
     rider, always within an aura, the triggers selected to fight and targeted on one rule, the hand-written
     `warlord_listed` and `army_rule_copy`, an aura's invulnerable save keeping a better one (D-172 sections 1-3). Three
     hull footprints (Harridan, Hierophant, Sporocyst; awaiting the user's spot-check), and the fetch-tool pass: 61
     datasheets gain list building (17 Tyranid ones; `D172_ListBuilding` in `tools/test_fetch_bsdata.py`). The coverage
     report: 991 of 1,086 datasheets load, 600 with list building, 462 rules by records. A replay with a harpooned charge
     (`tests/replays/m166_harpooned.json`); every older replay byte for byte the same. The self-review
     (`/code-review high --fix`) found one bug (the copied Shadow in the Warp attached to every model, not its bearers),
     fixed. The bot measurement met three fallbacks in one random-roster game (a stratagem payable only with a 15.01.01
     change after the opponent's increase): a roll window's Command Re-roll offer now counts the increase, and the bot's
     policy takes the change where its key is on or declines (D-172 section 7, `D172_Window`, `D172_Bot`, each failing
     without its fix). The full `ctest`: 3,809 tests green (6 failures on the first run, from the new ability, the
     record count and BSData's Mucolid Spores limit, fixed; then one client test of M149's offer semantics, which the
     final form keeps). The identity set
     on the final binary: all 21 runs identical to the M165 binary line for line (1,040 games: the thirteen runs at 40
     and the matrix at 75 with army rules off, the seven army-rules runs too, `ar_matrix` still `d15d3a672a7290bd`).
     The bot with army rules on (Release arena, Strike Force): the stock CSM list against the stock Tyranid list, two
     games with each side first, the Tyranids won all 4; random rosters of the two factions, 6 games, the Tyranids won
     4; every game finished clean (no rejected, reverted or fallback action), decision p95 0.22-0.31 s, max 5.7 s.
11. **M167: the allied units in the Chaos Space Marines catalogue** (high). The Chaos Daemons, Chaos Knights, Titans
    and Unaligned Forces units' rules a Chaos Space Marines army can take (answer 2), on the blocks of M158-M161; the
    9 rules that act only with another army faction get the status "not in play" (D-163 section 4). Split by faction if
    it runs long (134 texts). ✅ Done: D-173.
   - Acceptance: a record per text in `data/rules/chaos_chaos_space_marines/` with the vocabulary of D-164-D-172 (a text
     no block fits waits for M168 or becomes a named hand-written block), each tested (`AR_<Rule>`) and worded by the
     client without raw JSON (`M167_Cards`); the rules not in play with their own status; the coverage report
     regenerated; with army rules off every game byte for byte as before (the identity set); the bot measured with army
     rules on (the stock CSM Strike Force list against the stock Tyranid list); a replay; the full `ctest`.
   - Results: 139 records for the survey's 134 M167 rows and the nine allied rows of D-163 section 4 (123 applied, 15
     not in play: the nine and six Chaos Daemons detachment rules BSData links as shared rules; Executioner, Exploding
     Horrors, Horrible Fascination, Shadow Form and Unrestrained Terror wait for M168), each tested as `AR_<Rule>`
     (`tests/m167_records_test.cpp`: it reads, attaches to its datasheet's unit in a CSM army and is listed as applied
     or not in play) and worded by the client (`M167_Cards`); three gap records (the Soul Grinders' and the Chaos Land
     Raider's Damaged, Murderlust, Xirat'p's Sorcerous Barrages) and the Predators' and Vindicator's ids on M164's
     Damaged. New forms: the inventory status `not_in_play`, `"any_army_faction"`, a stated cost multiplied (Striding
     Colossus, `stated_cost`, read by every cost check, the client's label and the bot's forecast), the units hit by
     named weapons, the enemy unit selected to fight as the subject, a core ability granted to the led unit (D-173
     sections 2-3). The coverage report: 1,566 rules by records, 57 not in play (the records apply wherever their
     datasheets are offered: the Chaos Daemons, Chaos Knights, Titanicus and the legions' catalogues too). A replay of
     Searing Flames (`tests/replays/m167_searing_flames.json`); every older replay byte for byte the same. The
     self-review found three bugs, fixed (D-173 section 6). The full `ctest`: 3,962 tests green (one failure on the
     first run, the shipped-record count, fixed; green again after the review's fixes). The identity set on the final
     binary: all 21 runs identical to the M166 binary line for line (1,070 games, `ar_matrix` still
     `d15d3a672a7290bd`). The bot with army rules on (Release arena, Strike Force): the stock CSM list against the stock
     Tyranid list, two games with each side first, the Tyranids won all 4; random rosters of the two factions, 6 games,
     the Tyranids won 4; every game finished clean (no rejected, reverted or fallback action), decision p95 0.20-0.29
     s, max 5.5 s.
12. **M168: the long tail of both** (xhigh). The 22 rules M157 names (D-163 section 2: new units added to the army,
    Tunnel Markers, a charge or shooting out of phase, enemy units moved over, swaps and Split, models set back up,
    and four of a kind), and every text D-168 to D-173 left waiting for M168. Split by the coordinator's ruling of
    2026-12-17 (D-174 section 2): M168 closes with the texts that fit the record format and the muster rules, M168b
    takes the heavy ones. ✅ Done: D-174.
   - Acceptance: a record per text in `data/rules/<catalogue>/` with the vocabulary of D-164-D-173 (a text no block fits
     gets a new block case or a named hand-written block, never code keyed on a rule's name), each tested
     (`AR_<Rule>`) and worded by the client without raw JSON (`M168_Cards`); Head Taker and Terrifying Assault re-read
     for D-173 section 12's measuring; the coverage report regenerated; with army rules off every game byte for byte
     as before (the identity set); the bot measured with army rules on (the stock CSM Strike Force list against the
     stock Tyranid list); a replay; the full `ctest`.
   - Results: 43 records (19 new Chaos Space Marines texts, 21 Tyranid ones, Head Taker, Terrifying Assault and Feed the
     Swarm re-read; 40 new files), each tested as `AR_<Rule>` (`tests/m168_records_test.cpp`) and worded by the client
     (`M168_Cards`), the four muster rules in the muster checks, the builder and the game (`D174_Muster`,
     `M168_Builder`), the new forms played in `tests/m168_engine_test.cpp` (Feel No Pain through the state, [BLAST]'s
     fewer than five, a selection twice, Neurocytes, retaliation, an automatic Deadly Demise, Malign Sacrifice, option
     dice, Eye of the Gods twice). The coverage report: 1,632 rules by records (1,562 before), 49 hand-written; the
     Chaos Space Marines catalogue's detachment rules 19 of 19, its stratagems 90 of 93; the Tyranids' 16 of 17 and 45
     of 51. A replay of Malign Sacrifice (`tests/replays/m168_malign_sacrifice.json`); every older replay byte for byte
     (the generators of five that build their games from the stock lists' rules leave M168's rules out, D-174 section
     10). The behaviour tests found Neurocytes reading itself (fixed: the datasheet name, and a load check); the
     self-review found two bugs, fixed with tests (D-174 section 8), and Codex's first review five (Corrosive Viscera's
     WHEN and 01.07, Brutal Attrition's dice, Singular Purpose's objective, the older replays; D-174 section 10), its
     second three (Protean Purpose keeping Singular Purpose's Feel No Pain, the builder's CHARACTER from the roster,
     Broodguard Impulse after its TARGET's destruction; D-174 section 11) and its third two (Eye of the Gods' one
     CHARACTER model, Null Nodules from the attack it is used on; D-174 section 12); its fourth and fifth asked for
     round-trip tests (added, one for every new flow field) and Null Nodules against 24.10's mortal wounds (not
     allocated: kept, D-174 section 13), its sixth two (Feed the Swarm's once-a-phase regeneration, Brutal Example's
     model after the Overwatch shots; D-174 section 14). The full `ctest`: 4,057 tests green
     (Linux, GCC Debug). The identity set: all 21 runs (the 14 with army rules off, and
     the 7 with army rules on: the stock lists, random armies and the matrix) line for line as the base binary's,
     decision times apart. The bot with army rules on (Release arena, Strike Force): the stock CSM list against the
     stock Tyranid list, two games with each side first, the Tyranids won all 4; random rosters of the two factions, 10
     games, the Tyranids won 6; every game finished clean (no rejected, reverted or fallback action); decision p95
     0.45-0.50 s, max 10.5 s, measured while the full `ctest` ran beside it.
12b. **M168b: the long tail of both, part 2** (xhigh; the coordinator's ruling of 2026-12-17, D-174 section 2; batch
    mode, no plan mode). ✅ Done: D-175. The 32 heavy texts M168 left (D-174 section 2: new units added to the army, Tunnel markers, a
    charge or shooting out of phase, enemy units moved over, swaps and Split, models set back up, close quarters and
    terrain, and the rest), and the fetch-tool correction for the Pink Horrors' Blue and Brimstone Horror profiles
    (BSData has none; Wahapedia's datasheet 000002584 lists them) through `tools/bsdata_corrections.json`.
   - Acceptance: a record per text (a new block case or a named hand-written block where none fits, never code keyed on
     a rule's name), each tested (`AR_<Rule>`) and worded by the client without raw JSON; the Horror profiles with the
     fetch tool's tests and the data regenerated; the coverage report regenerated with nothing "not applied" in the two
     catalogues but the Crucible; with army rules off every game byte for byte as before (the identity set); the bot
     measured with army rules on; a replay where play changes; the full `ctest`.
   - Results: 32 records (18 Chaos Space Marines texts, Split as the Blue and the Pink Horrors' two; 14 Tyranid ones),
     each tested as `AR_<Rule>` (`tests/m168b_records_test.cpp`) and worded by the client (`M168b_Cards`), the new forms
     played in `tests/m168b_engine_test.cpp`, the bot's answers in `tests/ai/m168b_test.cpp`. New forms (D-175 section
     2, `core/engine/long_tail.cpp`): a unit added to the army or set up by a rule (`place_unit`, the `SetUpByRule`
     decision, the templates built with the game, the inventory's added datasheets), markers (`place_marker`, the
     `PlaceMarker` decision, `GameState::markers`), Floating Death's detonation, Split's models, Chirurgeon's model set
     back up (`RollDice{SetBackUp}`), Horrors are Pink's datasheet switch, Falsehood's Leader attached in play, Soul
     Link's abilities lent, Guns Blazing's shooting (the `RuleShoot` decision) and Merciless Pursuit's charge out of
     phase, attacks cancelled or dropped, an arrival denied, the enemy units a move passed over, Siege Shield's close
     quarters, the Fortifications' hand-written rules and a stratagem once per battle. The Pink and Blue Horrors' Blue
     and Brimstone Horror profiles from the corrections table (kind `add_model_types`, Wahapedia's datasheets 000002584
     and 000002583; `D175_AddedModelTypes`), the data regenerated. The coverage report: 1,684 rules by records (1,632
     before), 52 hand-written; nothing "not applied" in the two catalogues but the Crucible and the Alpha Warrior
     (`D175_Survey`). A replay of Seed Spore Mines (`tests/replays/m168b_seed_spore_mines.json`); every older replay
     byte for byte. The self-review and the full test run found seven bugs, each fixed with a test (D-175 section 9: a
     rule's D3 mortal wounds skipped, a rule's set-up refused, a rule's shooting against 10.02, Command Re-roll on a
     surge move's distance, Mortal Thralls' shooting type and [ONE SHOT], Screaming Descent through a `deny_set_up`
     aura, the grants of abilities lent, switched or added in play). Codex's seven review rounds (D-175 sections 10-16):
     the first found five gaps (Split's models within Engagement Range, Soul Link on its bearer's own unit, Aerial
     Seeding after Rapid Ingress, Guns Blazing when its target was destroyed, Fortification's exception), the second
     five (Catalytic Biofortification before [DEVASTATING WOUNDS], Malign Cover over the attacking unit, a Tunnel Marker
     near a rule's set-up, Falsehood only from Reserves, Synaptic Goading's objective marker), the third four (Siege
     Shield against an engaged MONSTER, Formless Horror and re-targeted attacks, Aerial Seeding with automatic
     deployment, the rule charge's state), the fourth five (Guns Blazing's one target, Formless Horror in melee, a
     rule's set-up by hand in the client, Chirurgeon's D6 before the end of the phase's rules, Tunnel Marker areas in the
     set-up scan), the fifth three (a unit set up from Reserves making no other move, Mortal Thralls' visibility, a
     Tunnel Marker placed by hand), the sixth three (Aerial Seeding's exemption from the 50% in the battle's and the
     list's checks, the surge state round-tripped, the markers drawn on the board), and the seventh asked for the rest
     of the new state round-tripped (added; no code changed); each fixed and tested. The full `ctest`: 4,113 tests green
     (Linux, GCC Debug; more round-trip tests since). The identity set: all 21 runs line for line as the M168 binary's
     (595 games with army rules off, 315 with army rules on, the `state` hashes included). The bot with army rules on
     (Release arena, Strike Force): the stock lists, 4 games, the Tyranids won all 4; 20 random rosters of the two
     factions (10 on the house mission, 10 on the pack), 4-6 and 3-7; every game clean (no rejected, reverted or fallback
     answer); the measurement found Guns Blazing's shooting aimed at another unit by the Shooting phase's plan, fixed by
     the rule's preferred answer (`M168b_Bot`). The Windows build refused the event parser's 128-deep if-else chain
     (C1061): split in two.
13. **M169: the client and the bot** (xhigh; batch mode, no plan mode). ✅ Done: D-176. Words for every new block case, the new
    positional decisions, the chooser's turn horizon and re-measuring the off keys (answer 7), and the two wording slips
    (answer 9). The user's priority since the playtest holds: a bot that plays its army's rules and makes a fun game
    over a statistically stronger one (D-162).
   - Acceptance: every record shipped (`data/rules/**`) and every test-only record (`tests/data/rules/`) worded on its
     card without raw JSON or a raw key (`M169_Cards`, over the whole vocabulary of M158-M168b); the new positional
     decisions answered by a human in the client (a rule's set-up, a marker, a rule's shooting at its one target, a
     rule's surge and charge; a model set back up is placed by the engine) and weighed by the bot where it has a choice;
     the chooser's playouts to the end of the turn (a key, measured), then `stratagem_discounts` and `rule_choices`
     re-measured with army rules on; the two slips fixed (a window offering only rules declines with a plain label, a
     loaded save's melee pre-roll card says "fight"), the off view changing by those words only; with army rules off
     every game byte for byte as before (the identity set) but those words; the army-rules identity set re-recorded
     where play changes; a replay where play changes; the full `ctest`.
   - - Results: the client words all 726 record files (612 shipped, 114 test-only) without raw JSON (`M169_Cards`: a
     handle reads with spaces, an aura's range given as a record value reads as the value); the two slips fixed (a
     window offering only rules declines with "Decline", one offering both with "Use none"; a loaded save's melee card
     reads the attack flow and says "fighting", army rules off too); a rule's shooting opens the shooting editor on its
     unit with only its target and a Decline button; a game saved at a rule's set-up now loads (the state JSON took no
     unit waiting to be set up during the battle). The bot (`normal/rule_positions.hpp`, key `rule_positions`): a rule's
     set-up scored as an ingress arrival over the engine's proposal and a scan towards each enemy unit and objective, a
     marker farthest from the enemy, a rule's surge move made; a rule's charge was already the charge planner's. The
     chooser's turn horizon (`chooser_turn`): playouts to the next turn's Movement phase, every unit shooting in them
     (`playout_shot`). Measured (D-176 section 6; each key off alone against the full set, 400 games, 1,598 clean, the
     other two one game's reset by the bot's movement code, D-018): `chooser_turn` 199-201, `stratagem_discounts`
     203-197, `rule_choices` 201-199 on the stock lists, `rule_positions` 195-205 on random Chaos Space Marines and
     Tyranids rosters; by the user's priority (D-162) a key that makes the bot play more of its rules is on unless
     clearly worse: `chooser_turn` on (six traced games: 183 rule uses against 159, Black Crusade 12 times against
     none), `stratagem_discounts` on (137 stratagems against 116), `rule_choices` off (D-092), `rule_positions` on
     (Spore Mines set up and surge moves made); the turn horizon about doubles the bots' thinking at Strike Force (p95
     0.7 s, max 9.5 s). The measurement found two faults, fixed before the numbers above (D-176 section 10): turn
     playouts stopped at different points past the turn (one answer valued after the next Command phase's scoring), and
     the loop guard took two rules used in a row for a loop (its hash read no rule use). The self-review found four (a
     playout's surge restarted until its step cap, a rule's shooting with no Decline button and Fire Overwatch's hint,
     two tests); the full test run found the marker rings drawn with trigonometry (D-054's constant table now) and
     Skulking Horrors now taken by the default bot (the old test pinned to the M168b bot, `without_m169()`). The
     identity set: all 21 runs line for line as the M168b binary's (595 games with army rules off; 315 with army rules
     on and `chooser_turn=0,rule_positions=0,stratagem_discounts=0`); the seven army-rules runs re-recorded at the new
     defaults (`docs/dev/bot_arena.md`). A replay of the bot making a rule's surge move, which the M168b bot declines
     (`tests/replays/m169_rule_surge_bot.json`); every older replay byte for byte. The full `ctest`: 4,163 of 4,163
     passed (106 disabled regeneration and seed-search tests not run).
14. **M170: the review** (high). Coverage, soaks, the reader re-measured, and batch 4.3 (Space Marines, the next faction
    in the user's order) proposed. ✅ Done: D-177 (`docs/dev/reviews/2026-12-20_phase4_batch42_review.md`).
   - Results: no engine, client or bot code changed. The coverage table regenerated unchanged (10,518 rules: 1,684 by
     records, 52 hand-written, 57 not in play; nothing "not applied" in the two catalogues but the Crucible's two, whose
     reason still reads "no record yet": M171). A bot game with each of the 27 detachments (the catalogues offer 27,
     not 26) with army rules on: random Chaos Space Marines against Tyranids rosters at Strike Force, one seed per
     detachment on the house mission and the 14 seeds covering all 27 on the house mission and the pack, 43 games, every
     one finished clean (no rejected, reverted or fallback answer); a decision of the detachment's own taken in 19 of the
     27 (the other eight's rules are passive or mandatory). The soak with army rules on (`--soak 1 --games 3`): 108 of 108 rows clean, 216 games clean.
     The reader re-measured (`--as-of m169 --not-applied`, the forms frozen): 17.6% of every faction's rules not applied
     drafted whole (14.0% with M151's blocks), Space Marines 16.4%, Necrons 21.4%, a hand check of 12 drafts 10 right:
     no drafting tool. The bot's decision times at Strike Force (the 41 traced games): the chooser's reaction-window
     playouts are 53% of the thinking and 21 of the 24 slowest decisions (up to 42.6 s, battle round 1 of the largest
     armies), the move planner 39% (up to 12.7 s); a game's p95 0.33 s at the median, 3.2 s at most. Open for the user:
     twelve hull footprints to spot-check, the Lord of Skulls and five allies without a hull source, batch 4.2's mouse
     checks. Batch 4.3 proposed and planned from the coordinator's rulings (below). GCC 13 at `-O3` fails the Release
     build on a false positive in `scenario_loader.cpp` (built with `-Wno-error=maybe-uninitialized`; fixed in M171).

**Done when** (batch 4.2), for Chaos Space Marines and Tyranids, by the roadmap's "a faction is done when":
- every datasheet loads (Crucible excepted) and every datasheet ability, army rule, detachment rule, enhancement and
  stratagem the faction's catalogue offers is applied, by a record or a hand-written rule, and tested; for Chaos Space
  Marines that includes the allied units' rules (answer 2);
- with army rules on, a bot-against-bot game with each detachment (26; the catalogues offer 27, all played by M170:
  D-177) runs to the end clean, and the soak with army rules on stays clean for every faction;
- with army rules off every game plays byte for byte as before (the identity set), and the army-rules identity set is
  re-recorded where play changes by design;
- the coverage table shows both factions' rules with nothing "not applied" but Crucible and the rules not in play in
  a Chaos Space Marines army (D-163 section 4, the user's approval);
- the review has proposed batch 4.3.

Risks (the review's section 7.5): about 550 rules against 4.1's 44, so the milestone count is an estimate and M157 may
move rules between milestones; every block case must cost nothing with army rules off; the bot's decision times at
Strike Force with every detachment's rules; BSData and Wahapedia texts differ in places; the hulls need the user's
spot-check; build time and disk.

Open for the user (batch 4.2):
- D-163's own decisions (sections 3, 5 and 6), above all: Afflicted as -1 T only in a Chaos Space Marines army, the
  Titanicus Traitoris keyword swap applied to records' filters, the Traitor Enforcer's keywords corrected through the
  table rather than by reading model entries' categories (its HERETIC ASTARTES faction keyword left unread), one record
  for a text on several datasheets, and the detachments' split between M162 and M163.
- M170's review (D-177; `docs/dev/reviews/2026-12-20_phase4_batch42_review.md` section 6): the twelve hull footprints
  awaiting the user's spot-check (the Rhino, the four Titans, the Chaos Land Raider, Predators, Vindicator and
  Noctilith Crown, the Harridan, Hierophant and Sporocyst) and the hulls still without a source (the Khorne Lord of
  Skulls, the one own datasheet of the two factions that doesn't load; among the allies the Chaos Acastus Knights, the
  Feculent Gnarlmaw, the Skull Altar, the Sentry Gun and the Breaching Robot); the manual mouse checks of batch 4.2 on
  Windows (its section 6.3); the own decisions of D-164 to D-176 it lists (section 6.1).

### Batch 4.3: Space Marines with the chapters (M171 onwards)

Proposed by the batch 4.2 review (M170, D-177, `docs/dev/reviews/2026-12-20_phase4_batch42_review.md` section 7) and
planned from the coordinator's rulings on its eight questions (2026-12-20), under the project's standing rule (Phase 4
runs without waiting for the user; the coordinator answers batch-review questions and each answer is recorded as a
ruling here). Space Marines are second in the user's faction order (2026-12-08): "Space Marines, with the chapters".

**The coordinator's rulings on the review's eight questions (2026-12-20).**
1. **Scope:** the twelve Space Marines catalogues (Space Marines and the eleven chapters) in one batch, block cases
   first.
2. **Allied units:** in, as batch 4.2 included Chaos Space Marines' (the user's answer 2 of 2026-12-14): the rules of the
   Agents of the Imperium and Imperial Knights library datasheets the catalogues offer (about 90 texts; M180).
3. **Datasheets:** M172 covers the 11 Space Marines datasheets that don't load, the 70 that load without list building,
   and the ten Chaos Space Marines ones without list building (the review's section 6.4).
4. **Crucible:** stays out (batch 4.2's answer 5), its reason in the coverage report fixed in M171.
5. **The sentence-form reader:** triage only (no drafting tool); re-run at batch 4.3's review.
6. **The bot's time at Strike Force:** M182 bounds the chooser's playouts by a budget, measured so the bot uses no fewer
   rules (D-162's priority).
7. **The own decisions of D-163 to D-176:** accepted; the shortlist stays open for the user ("Open for the user").
8. **M171 fixes** GCC 13's `-O3` false positive in `scenario_loader.cpp` and the Crucible's reason, with its full
   `ctest`.

The batch keeps 4.2's way of working: batch mode (each milestone starts from the previous one's handoff; a rule the
text leaves open is decided conservatively and marked "own decision" in its decision file, D-178 onwards), records
written by hand, each milestone with its full section here when it starts, tests (`AR_<Rule>_*` for records), a replay
where play changes, the full `ctest` and both identity sets, and a PR merged into `main` after Codex's review.

1. **M171: the survey and the design of batch 4.3** (xhigh, plan mode). ✅ Done: D-178; the design approved by the
   coordinator on 2026-12-20, with M174 split into M174 and M174b and the five findings ruled as proposed. Every text
   left (about 490 Space Marines texts and about 90 allied ones) classified by block, case and milestone (the reader's
   triage checked by hand); the new cases' vocabulary fixed (Combat Doctrines, the army's selections and the chapters'
   restriction, psychic levels, tokens and terrain conditions, weapon abilities changed, moves); the long tail named.
   With it, ruling 8's two fixes.
   - Acceptance: the survey in `docs/dev/coverage/batch43_survey.{md,json}`, a row per text with its cases and record
     milestone, `D178_Survey` checking every rule not applied in the twelve catalogues has one; the vocabulary in D-178
     section 2; the Crucible's records (`"not_in_play": {"crucible": true}`, `D178_Crucible`) with the coverage report
     regenerated; GCC 13's `-O3` Release build without `-Wno-error`; the full `ctest`.
   - Results: 587 texts (642 source keys) and 22 texts of the 11 datasheets that don't load (case X7): 609 rows, 665
     keys; 458 need no case of an engine milestone or the long tail; texts needing each engine milestone's cases M173
     61, M174 37, M174b 51; records by milestone M171 6, M172 3 (no record: corrections), M175 92, M176 91, M177 66,
     M178 118, M179 139, M180 80, M181 14. 38 cases for M173-M174b (8, 13, 17), 12 long-tail cases and 8 X cases (not in play,
     Crucible, already played, Wahapedia's options, stale links, Lemartes' Feel No Pain, the datasheets that don't
     load, Leader of Astartes typed as a core ability). The coordinator's rulings of 2026-12-20: M172 drops BSData's
     stale Templar Vows army-rule links (50 datasheets) and the Crusader Squad's Attached Unit by a sourced correction
     (app data version 963), the Vow-sworn Crusaders rule a record of M176; the Chief Librarians' psychic abilities, the
     Lion's Primarch abilities and the Imperium's Sword's weapon from Wahapedia, keyed by BSData's entry; Lemartes'
     Feel No Pain 6+ corrected in M172; already-played rows marked by their record milestones, Code Chivalric not in
     play (D-173); the Crucible out by a record form, written here. 8 Crucible records (the Crucible army rule is one
     text in 20 catalogues; Moment of Glory one key of the Zealot row) make 8 rows of the two batches and that key not
     in play with the reason "D-178: out: Crucible content (D-163 section 4)"; the two catalogues of batch 4.2 have
     nothing not applied; the report: 7,854 rules not applied, 195 not in play. GCC 13's `-O3` Release build with
     `-Werror` is green. The full `ctest` (Release, GCC 13): 4,171 of 4,171 passed (106 disabled regeneration and
     seed-search tests not run).
2. **M172: the datasheets** (high). ✅ Done: D-179. List building for the 70 Space Marines and the ten Chaos Space
   Marines datasheets without it (the fetch tool's forms), the eight hulls' footprints from sourced sizes for the user's
   spot-check, the Captain on Bike's and Kaius Konorius' bases, the Wolf Guard Headtakers' Hunting Wolves. With D-178's
   data rows: the stale Templar Vows and Crusader Squad Attached Unit links dropped by a sourced correction (X5),
   Lemartes' Feel No Pain 6+ (X6), the 22 texts of the datasheets made to load checked against the survey's rows (X7),
   and Leader of Astartes read as Roboute Guilliman's own ability, not an unreadable core ability (X8).
   - Rules: 02.06 and 02.07 (D-079's list building), 17.02 (hull footprints, D-117), 24.01 and 24.12 (D-105's typing,
     Feel No Pain), 25.03-25.04 (copy limits left to a detachment's muster rule, D-172).
   - Acceptance: each new fetch-tool form tested on synthetic BSData (`D179_*` in `tools/test_fetch_bsdata.py`), every
     datasheet that had list building read exactly as before; the engine's new forms (an option's non-weapon wargear,
     a unit limit over several model types) loaded, checked and refused when malformed (`D179_*` in
     `tests/m172_datasheets_test.cpp`); the hull kits sourced and marked for the spot-check; the corrections sourced
     and applied at the pin (`D146_Corrections`); Roboute Guilliman builds; the coverage reports regenerated
     (`D137_Datasheets`, `D139_RosterData`, `D147_ArmyRulesReport`, `D178_Survey`); the full `ctest`.
   - Results: 1,003 of 1,086 datasheets load (was 991) and 739 have list building (was 600:
     139 gain it, 54 of them in the Space Marines catalogues and Chaos Space Marines; none that had it changes). Of the
     77 the ruling names, 46 have list building (40 of 67 Space Marines, 6 of 10 Chaos Space Marines); the other 31 keep
     their reason in the report and go to M181 (D-179 section 1). Of the 11 that didn't load, 8 load with list building
     (the three Land Raiders, the Baal Predator, the Astraeus and the Thunderhawk Gunship from sourced kit sizes awaiting
     the user's spot-check; the Captain on Bike and Kaius Konorius by a base correction) and the Wolf Guard Headtakers
     load without it; the Drop Pod and the Invader ATVs still have no sourced footprint. Corrections: 113 Templar Vows
     links and the Crusader Squad's Attached Unit dropped, Lemartes' Feel No Pain 6+, the two bases (141 in the table);
     unreadable core abilities 3 (was 14). The V1 scenarios and fixtures play a frozen copy of the Intercessor Squad as
     M171 left it (D-145's mechanism, D-179 section 7), so every replay, save and arena line is unchanged. Tests: 13
     `D179_*` tool tests (158 in all) and 11 `D179_*` engine tests; the full `ctest` 4,182 of 4,182.
3. **M173: Combat Doctrines and the army's selections** (xhigh). ✅ Done: D-180. A doctrine active per unit, each
   selected once per battle, extra uses, a unit's own, always active, the condition "if the X doctrine is active for
   your unit"; Templar Vows; the chapters' restriction as a muster part (the builder, the checks, random rosters, the
   importer). Every survey row with an M173 case is written as a record by M175-M181, so M173 ships no record: its
   forms are tested on test-only records (`tests/data/rules/d180_*.json`).
   - Rules: 01.03 (the rules' sequencing), 02.01.01 (app: a datasheet's name is a keyword), 08.04 (the Command phase's
     rules), 15.01 (a stratagem's TARGET), 19.01-19.04 (leading a unit), 25.04 (the army's restrictions); the texts of
     D-178 section 2's CD1-CD4 and AS1-AS4 (the survey's rows, Wahapedia's Combat Doctrines, Strategic Acumen,
     Demi-company Commander, Adaptive Strategy, Mission Tactics with Deathwatch Allies and the chapters' restrictions).
   - Acceptance: a doctrine's definition, the doctrine step (selected, every option, copied, in addition, for units of
     a filter, a unit, a TARGET or a selection), each doctrine once per battle with extra selections, a doctrine always
     or never active, the condition and "if your army includes", read strictly and refused when malformed with their
     reason (`D180_Records`), each played on test-only records (`D180_Doctrines`); the muster parts `cannot_include`,
     `allies` and a datasheet ability's selection that `leads` in `army_problems`, random rosters and an imported
     roster (`D180_Muster`) and the builder (`M173_ArmyBuilder`); every new record form worded by the client
     (`M169_Cards`); the identity sets unchanged; the full `ctest`.
   - Results: the forms of CD1-CD4 and AS1-AS4 (D-180) on 11 test-only records; 22 `D180_*` tests and
     `M173_ArmyBuilder`; the code review's two fixes (an extra selection ends with its rule's models; a bodyguard gains
     its leader's `"leads"` abilities in a custom battle's scenario) and Codex's five (a doctrine read at any depth of a
     doctrine block's filters refused; another friendly unit's use read with the trigger's own facts; a selection that
     leads grants set-up abilities alone, to every part of the unit it leads; no W in a doctrine). No shipped record
     changes, so the coverage reports regenerate unchanged (10,671 rules: 733 by the engine, 1,684 by records, 8,007 not
     applied, 195 not in play). The identity set: the thirteen runs at 40 games and the matrix at 75 (army rules off)
     identical, line for line, to the M172 binary (595 of 595 games), and the seven army-rules runs (315 games) too, the
     `state` hash included (`ar_matrix` still `97bbc4d85989326c`); the arena binary was built before the review's fixes,
     which reach only forms no shipped record uses (a parse refusal, `"leads"`, another friendly unit's use). The full
     `ctest` (Release, GCC 13): 4,205 of 4,205 (106 disabled regeneration and seed-search tests not run).
4. **M174: psychic levels, tokens, terrain and the other conditions** (xhigh). Librarius' levels and the psychic roll,
   the Teleport Homer token set up at the start of the battle, the terrain-area, entrenched and "not set up this turn"
   conditions, hidden as a condition and after shooting, an objective's state, S against T, this turn's events, small
   counts, a save against an attack filter, a lifetime and a trigger (D-178 section 2: PS1, TR1-TR3, HD1, TK1, OB1,
   CN1-CN3, SV1, DU1, TG1; 37 texts). Done: D-187. Every survey row with an M174 case is written as a record by
   M175-M180, so M174 ships no record: its forms are tested on test-only records (`tests/data/rules/d187_*.json`).
   - Rules: 01.07 (battle-shocked), 03.02.03 (app: redeploying), 09.04, 09.05 (Remain Stationary, a Normal move),
     11.04 (Before Moving: charge targets), 13.01, 13.09, 13.10 (terrain areas and features, hidden, obscuring), 14.02,
     14.03 (objective control, securing), 15.01.01 (a stratagem's cost changed), 15.07 (Rapid Ingress), 20.04 (an
     ingress move's area), 22.03 (Psychic Attacks), 24.16 ([HEAVY]'s set-up and 3"); the texts of D-178 section 2's
     cases (Librarius, Psychic Hood, Teleport Homer, Defensive Mastery, Priority Target Identified, Malefic Wardings,
     Pious Fervour, Redeemer of the Lost, Warrant of Trade, Ram Jets, BLAZING EARTH, the snares).
   - Acceptance: each form read strictly and refused when malformed with its reason (`D187_Records`), each played on
     test-only records (`D187_*`); every new record form worded by the client (`M169_Cards`); the identity sets
     unchanged against the pre-M174 binary (latest `main`); the full `ctest`.
   - Results: the forms of PS1, TR1-TR3, HD1, TK1, OB1, CN1-CN3, SV1, DU1 and TG1 (D-187) on 20 test-only records; 26
     `D187_*` tests; D-167's reader case of a save's `"attacks"` now refuses `"closest"` (SV1 allows `"psychic"` and an
     attacker). The code review's six fixes: a phase's `destroyed_model` cleared as the phase ends; psychic levels reset
     and objectives dropped for units in Strategic Reserves or embarked; a spent psychic level refused at validation;
     Rapid Ingress by its unit's token offered and accepted when 20.04's area has no set-up; a JSON string compared as a
     string (MSVC); round-trip tests of every new state field. No shipped record changes, so the coverage reports
     regenerate unchanged (10,671 rules: 733 by the engine, 1,684 by records, 8,007 not applied, 195 not in play).
     Codex's first round: a snare's end step reads the objectives as its rule starts (its mortal wounds may destroy the
     unit first), and attacks whose saves differ by their attacking model are split into batches (04.03); the
     `"destroyed_model"` credit stays D-170's (its wording in D-187 corrected). Its second: the rules at a phase's end
     read the objectives a unit was controlling at the end of the phase before (`Unit::controlling_objectives` until the
     end step is left), and with a record that reads `"hidden"` a unit's ranged attacks are recorded as they start, not
     as it is selected to shoot (13.09). Its fourth, on the head rebased after the new client look (D-190): a T query
     with Combat Doctrines in play no longer reads the conditions of an effect that modifies no T, so near's
     `"toughness_at_least_own"` can't recurse (the reader refuses it where its effect modifies T or defines a doctrine).
     The identity sets on the code before the fourth round (which reaches no shipped record): the thirteen runs at 40
     games and the matrix at 75 (army rules off) identical, line for line, to the pre-M174 binary on `main` (246f5bb,
     after M156d; 595 of 595 games), and the seven army-rules runs (315 games) too, the `state` hash included
     (`ar_matrix`'s lines `bf59a7b875e4a40b`). The full `ctest` (Release, GCC 13): 4,311 of 4,311 before its last rebase, and
     4,333 of 4,333 on the merged head (M174b's correction; 106 disabled regeneration and seed-search tests not run).
4b. **M174b: moves, transports, actions and weapons** (xhigh; the coordinator's split of M174, 2026-12-20, D-178). A
   surge move to an objective, a move ending in objective range, MOBILE granted, the objective consolidation mode, no
   Fall Back; embarking and disembarking by a rule and the transports' data; action eligibility; a bodyguard list
   widened; weapon abilities removed and granted, effects on some weapons, a Range modifier, a weapon added by an
   enhancement, a wound as a Critical Wound; re-rolls of random A, hazard and wound rolls of 1-2; stratagem targeting
   and a rule's shooting (D-178 section 2: MV1-MV5, TP1-TP2, AC1, AT1, WA1-WA5, RR1, ST1-ST2; 51 texts). Done: D-189.
   Every survey row with an M174b case is written as a record by M175-M180, so M174b ships no record: its forms are
   tested on test-only records (`tests/data/rules/d189_*.json`).
   - Rules: 06.03 (hazard rolls), 09.07 (Fall Back), 12.08 (app: Objective Consolidation), 13.06 (MOBILE), 15.01, 15.05
     (Explosives), 15.09 (snap shooting), 16.01 (actions), 18.01-18.07 (transport capacity, embarking, disembarking;
     18.06 Assault Disembark and 18.07 Shock Disembark the app's, D-093), 19.01 (Leader), 21.02 (surge moves), 24.05
     ([BLAST]), 24.06 ([CLEAVE]), 24.15 ([HAZARDOUS]), 24.30 ([RAPID FIRE]), D-069 (random A); the texts of D-178
     section 2's cases (Purge and Sanctify, Purgation Push, Unstoppable Advance, Establish Supremacy, Black Rage, Assault
     Ramp, Rapid Disembarkation, Aggressive Disembarkation, Duty Is Never Done, Burning Vengeance, Drop Pod Assault,
     Faithful Cenobytes, Authority of the Inquisition, Damocles-Class Uplink, Storm and Secure, Tactical Mainstay,
     Attached Unit, Walking Fortress, Codex Fire-Patterns, Forged in Fire, Kraken Rounds, Imperium's Sword,
     Shieldbreaker, Nightforged Battery, Eye of the Pack, Rites of Thermal Appeasement, Inner Circle, Coronal Susurrant,
     Gheistskull, Power of the Machine Spirit).
   - Acceptance: each form read strictly and refused when malformed with its reason (`D189_Records`), each played on
     test-only records (`D189_*`); every new record form worded by the client (`M169_Cards`); the identity sets
     unchanged against the pre-M174b binary (latest `main`); the full `ctest`.
   - Results: the forms of MV1-MV5, TP1-TP2, AC1, AT1, WA1-WA5, RR1 and ST1-ST2 (D-189) on 39 test-only records; 41
     `D189_*` tests; WA5 needs no new form (D-169's Critical Wound on a successful roll). Two older tests follow the
     forms: `D148_Reader`'s refused grant is [TORRENT] now that [BLAST] is grantable, and D-167's refusal of an empty
     `"ineligible"` keeps its words with M174b's two after them. Found by the tests on the way: a block reader must not
     take its effect's first block for its own (a doctrine's definition reached `record_no_stratagems`), a rule's surge
     options merge `"instead"`, and an embarked unit's rule use is validated as it is offered. The code review's fixes:
     [HAZARDOUS] counted and modified through the same query (a removed one makes no roll), and a unit a rule lets start
     an action while battle-shocked keeps it when battle-shocked (the app's FAQ Q17); its three other findings are
     recorded for M179, M180 and M182 (D-189 sections 2 and 3). Codex's fixes: duplicated [BLAST], [CLEAVE] and [RAPID
     FIRE] take the best instance (24.02, D-071), only the removals every reader honours are accepted, a stratagem's
     shoot step reads the enemy unit its WHEN names (it had no target and lapsed), a Combat Disembark tried again in the
     phase resolves its selection's rules before its set-up (`DisembarkInProgress::selection_rules`), a Rapid Fire
     filter on S against T is read once the S is known, a [BLAST] granted only against some targets is refused at an
     engaged MONSTER or VEHICLE (17.03) and in close-quarters shooting (10.06) as the weapon's own, and the hazard
     modifiers' and normal-only shooting's round trips are tested. Each reads only a form no shipped record has, and no data weapon has a duplicated dice ability, so the
     identity sets stand. No shipped record changes, so the coverage reports regenerate unchanged (10,671 rules: 733 by
     the engine, 1,684 by records, 8,007 not applied, 195 not in play). The identity sets on the code after the review:
     the thirteen runs at 40 games and the matrix at 75 (army rules off) identical, line for line, to the pre-M174b
     binary on `main` (59d3f42; `main`'s three later commits change only the client: its start screen, its head-to-head
     tooltip and its Mission view; 595 of 595 games), and the seven army-rules runs (315 games) too, the `state` hash
     included (`ar_matrix`'s lines `bf59a7b875e4a40b`). The full `ctest` (Release, GCC 13), on `main`'s newest commit
     with Codex's fixes: 4,382 of 4,382 (106 disabled regeneration and seed-search tests not run).
5. **M175: the shared detachments** (high). Gladius Task Force and the fifteen 1-DP forces. Done: D-191.
   - Rules: 09.05 (Normal moves), 12.04 and 15.12 (Fights First, Counteroffensive's EFFECT), 13.09 (hidden), 14.02,
     14.03, 20.02 (Strategic Reserves), app 05.04.05 (fighting on death), D-097, D-153, D-165, D-180, D-187, D-189; the
     texts of the survey's 92 M175 rows (110 keys): the 16 detachment rules, their 33 enhancements and 59 stratagems.
   - Acceptance: every M175 row applied by its record but the ones that wait, each with its reason in D-191
     (`D191_Survey`); each record tested as `AR_<Rule>`; each new form read strictly and played (`D191_*`); every
     record worded by the client (`M169_Cards`); the coverage reports regenerated; the identity sets against the
     pre-M175 binary on `main` (7bf12e4), the army-rules set re-recorded where play changes by design; the full `ctest`.
   - Results: 108 records in `data/rules/imperium_space_marines/` (the 16 detachments' rules, 33 enhancements and 59
     stratagems, one per Wahapedia id; the nine texts several detachments list are the same record each time,
     `D191_Stratagems`), each tested as `AR_<Rule>` (94 tests), with the forms F1-F7 (D-191 section 2) on a test-only
     record (`tests/data/rules/d191_end_of_phase.json`) and the catalogue's own (13 `D191_*` tests). Two keys wait:
     Tactical Focus for M181 (a consolidation of D3+3" is no move step's) and Thief of Secrets for M177; Imperium's
     Sword and Venator Omni-Auspex are written from Wahapedia's text (BSData's is empty); the doctrines' definitions are
     M178's, so the records that read a doctrine are tested on D-180's test-only doctrines. Three older tests follow the
     data: `D148_Reader` counts 728 records, D-166's refusal names M175's `"M"`, and `M145_Builder` sees the Space
     Marines detachment rules applied. Found by the tests on the way: the Captain has no list building in BSData, so the
     tests muster a Chaplain. The code review's fixes: a record's roll set is always the roller's optional decision
     (Sudden Onslaught's was never offered; Altered Reality's three were already optional), and Point-Blank Brutality's
     TARGET is an engaged unit. The coverage reports regenerated: 10,671 rules, 733 by the engine, 2,887 by records,
     6,804 not applied, 195 not in play (from 1,684 and 8,007). The identity sets against the pre-M175 binary on `main`
     (7bf12e4): the thirteen runs at 40 games and the matrix at 75 (army rules off) identical, line for line (595 of 595
     games), and the seven army-rules runs (315 games) too, the `state` hash included (`ar_matrix`'s lines
     `bf59a7b875e4a40b`): the stock and matrix lists are Chaos Space Marines and Tyranids, and format-1 random armies
     have no detachment, so no run plays a Space Marines detachment. The full `ctest` (Release, GCC 13), after the
     review's fixes: 4,489 of 4,489.
6. **M176: the chapters' detachments, part 1** (high). Black Templars, Blood Angels, Dark Angels, Space Wolves. Done:
   D-192.
   - Rules: 03.04 (Engagement Range), 09.07 (Fall Back), 12.07 (pile-in and consolidation), 14.02, 14.03, 20.02, app
     05.04.05 (fighting on death), D-153, D-165, D-166, D-167, D-174, D-175, D-180, D-187, D-189, D-191; the texts of
     the survey's 91 M176 rows (92 keys): the twelve detachments' rules, enhancements and stratagems.
   - Acceptance: every M176 row applied by its record but the ones that wait, each with its reason in D-192
     (`D192_Survey`); each record tested as `AR_<Rule>`; each new form read strictly and played (`D192_*`); every
     record worded by the client (`M169_Cards`); the coverage reports regenerated; the identity sets against the
     pre-M176 binary on `main` (3674979), the army-rules set re-recorded where play changes by design; the full `ctest`.
   - Results: 90 records (22 in `data/rules/imperium_black_templars/`, 23 in `imperium_blood_angels/`, 22 in
     `imperium_dark_angels/`, 22 in `imperium_space_wolves/` and Unyielding Might in `imperium_imperial_fists/`: the
     twelve detachments' rules, enhancements and stratagems), each tested as `AR_<Rule>` (90 tests), with the forms
     F1-F8 (D-192 section 2) on six test-only records (`tests/data/rules/d192_*.json`) and the catalogues' own (12
     `D192_*` tests). Two keys wait for M181, with D-191's Tactical Focus: DEVOUT PUSH and Singular Will (a pile-in or
     consolidation move of D3+3" is no form's). The chapters' restriction is D-180's `"cannot_include"` on the nine
     detachment rules whose text says so. `D148_Reader` counts 818 records. The code review's fixes: No Barrier to
     Retribution's WHEN ("a normal/advance/charge move") holds at a charge declaration (a WHEN's `"moves"` are read only
     at a move's moments), the survey test requires every non-waiting rule of each detachment to be a record, and
     Inexorable Valour's units are recorded as the Fall Back move starts (before a Desperate Escape test can destroy a
     model). Codex being out of usage, a Claude review in its place (fresh reviewers of the engine code and of the
     records against their texts) found four records wrong and the records' tests thin: Grimnar's Mark's use now leaves
     the stratagem free for other units that phase (F10, `"uncounted"`; in play only once the end-of-phase window reopens
     after Heroic Intervention or Rapid Ingress, as for D-167's `"regardless"`: D-192's known limit), Focused Fury's [LANCE] reaches a led unit's
     bodyguard models, Dread Crusaders is the opponent's Charge phase's only, and Death Begets Vengeance needs an enemy
     destroyer (F9, `"by_enemy"`; its TARGET stand-in's 01.07 left as a reading, D-192 section 3), each with a test in
     play; a third round found In Sacrifice, Victory never offered (a destroyed unit has no models to be within range of
     an objective: its WHEN is now measured from its last model, F11; a fourth narrowed that to a positional WHEN, so that no other
     army's games change, `positional_filter`), with tests through a destroyed unit's window; a fifth came back with no
     bug (three latent gaps written into D-192 for M181); and three small slips (the F7 card's words, `"once_each"` refused on a choice of objective markers alone, no
     event for an empty `"count": "all"`). The coverage reports regenerated: 10,671 rules, 733 by the engine, 2,977 by records, 6,714 not applied,
     195 not in play (from 2,887 and 6,804). The identity sets against the pre-M176 binary on `main` (3674979):
     the thirteen runs at 40 games and the matrix at 75 (army rules off) identical, line for line (595 of 595 games),
     and the seven army-rules runs (315 games) too, the `state` hash included (`ar_matrix`'s first line
     `c97c1632e36ce678`): the stock and matrix lists are Chaos Space Marines and Tyranids, and format-1 random armies
     have no detachment, so no run plays a chapter's detachment; nothing to re-record. The identity sets were run again on the final engine, identical. The full `ctest` (Release, GCC 13): 4,601 of 4,601 (106
     disabled regeneration and seed-search tests not run).
7. **M177: the chapters' detachments, part 2** (high). Ultramarines, Imperial Fists, Iron Hands, Raven Guard,
   Salamanders, White Scars, Deathwatch. Done: D-193.
   - Rules: 12.02 (eligible to fight), 13 (terrain areas), 14.02, 15.01.01 (cost changes), 18 (transports), 20.02,
     24.09 (Deep Strike), D-167, D-174, D-180, D-187, D-189, D-191, D-192; the texts of the survey's 66 M177 rows and
     Thief of Secrets (D-191): the seven detachments' rules, enhancements and stratagems.
   - Acceptance: every M177 row applied by its record but the ones that wait, each with its reason in D-193
     (`D193_Survey`); each record tested as `AR_<Rule>`; each new form read strictly and played (`D193_*`); every
     record worded by the client (`M169_Cards`); the coverage reports regenerated; the identity sets against the
     pre-M177 binary on `main`, the army-rules set re-recorded where play changes by design; the full `ctest`.
   - Results: 66 records (6 in `data/rules/imperium_deathwatch/`, 10 in `imperium_imperial_fists/`, 10 in
     `imperium_iron_hands/`, 11 in `imperium_raven_guard/`, 11 in `imperium_salamanders/`, 7 in
     `imperium_ultramarines/`, 11 in `imperium_white_scars/`: the seven detachments' rules, enhancements and stratagems
     with Thief of Secrets), each tested as `AR_<Rule>` (67 tests), with the forms F1-F4 (D-193 section 2) on six
     test-only records (`tests/data/rules/d193_*.json`) and the catalogues' own (9 `D193_*` tests). Adept of the
     Omnissiah waits for M181 (a rule heard when another friendly unit is targeted). `D148_Reader` counts 884 records.
     The code review's fixes: a static "while" grant read for the unit (an attached leader without KILL TEAM), eligible
     to fight read in the Fight phase only. After M176's reviews, a fresh reviewer read the records against their texts
     (D-193 section 4): Burning Vengeance was never offered (its embarked TARGET read the deferred shooting, gone at
     has_shot: now the window's targets), Medusa's Wrath re-rolled one die of every roll (now once per phase per
     re-roll, the choice kept), Coronal Susurrant measured from the bearer alone (F4, `"from": "unit"`), six WHENs
     lacked the Shooting phase's player (39 earlier records have the same: noted for M181), Master of the Machine War
     is a selection (D-180); the thin tests now play what they name. The final diff's self-review: Burning Vengeance's
     window records its targets, Medusa's Wrath's limit is per unit, a `"from": "unit"` aura needs its bearer.
     The Claude review (Codex out of usage), round 1: Forged in Fire and Kraken Rounds at the Shoot step, Target Augury
     Web from the bearer's unit, two unused shapes tightened (D-193 section 4). The coverage reports regenerated: 10,671 rules,
     733 by the engine, 3,043 by records, 6,648 not applied, 195 not in play. The identity sets against main before
     the formations change (f2e41877): the thirteen runs at 40 games and the matrix at 75 with army rules off, and the
     seven with army rules on, all identical (no stock list or random army plays a chapter's detachment); nothing to
     re-record. After main's formations change (D-194) was merged in, a spot check against that main (stock A with army
     rules, random armies and the matrix, 10 games each) was identical too. The full `ctest` (Release, GCC 13): 4,688
     of 4,688 (106 disabled regeneration and seed-search tests not run).
8. **M178: the shared datasheet abilities and army rules** (high). The Space Marines' datasheet abilities, army rules
   and wargear abilities the twelve catalogues share. Done: D-195.
   - Rules: 01.05 (re-rolls and roll changes), 01.07, 09, 13.08-13.09, 14.02-14.03, 15.01.01, 15.08-15.10, 18
     (transports), 20.02, 22.01, 22.03, 24 (core abilities), D-149, D-150, D-164, D-167, D-170, D-174, D-175, D-180,
     D-187, D-189, D-191; the texts of the survey's 118 M178 rows: 100 datasheet abilities, 16 army rules (Combat
     Doctrines among them) and 2 wargear abilities.
   - Acceptance: every M178 row applied by its record but the ones that wait, each with its reason in D-195
     (`D195_Survey`); each record tested as `AR_<Rule>`; each new form read strictly and played (`D195_*`); every
     record worded by the client (`M169_Cards`); the coverage reports regenerated; the identity sets against the
     pre-M178 binary on `main`, the army-rules set re-recorded where play changes by design; the full `ctest`.
   - Results: 115 records (114 in `data/rules/imperium_space_marines/`, read for every chapter's catalogue by their
     keys, and the Victrix Honour Guard's Raise the Banner in `imperium_ultramarines/`, keyed by BSData's "Raise the
     Banner" with two spaces): 100 datasheet abilities, 16 army rules (Combat Doctrines among them) and 2 wargear
     abilities, each tested as `AR_<Rule>` (87 tests, some covering a datasheet's several rules), with the forms F1-F6
     (D-195 section 2) on the records and the parser (9 `D195_*` tests: the survey row by row, the round trip, one
     record per key, and every datasheet ability in play on a unit of its datasheet). Five rows wait for their data, not
     a form: Deployment Complete, Drop Pod Assault and the Drop Pod's Transport (the Drop Pod doesn't load), Aggressive
     Reconnaissance (the Invader ATV doesn't load) and Thunderhawk Cluster Bombs (display-only wargear). The seven
     Transport capacities are the inert hand-written `"transport_listed"`. `D148_Reader` counts 999 records. The code
     review's fixes: a cost change of `"regardless"` alone worded by the client (`M169_Cards`), and `"limit_as"` refused
     in a chain or on a cost change. The coverage reports regenerated after merging main: 10,671 rules, 733 by the engine,
     4,420 by records, 5,187 not applied, 195 not in play. The identity sets against main after M177 and D-194
     (2503971e): the thirteen runs at 40 games and the matrix at 75 with army rules off, and the seven with army rules on,
     all identical by the SHA-256 of their `game` lines (no stock list or random army has a Space Marines unit); nothing to
     re-record. The full `ctest` (Release, GCC 13): 4,784 of 4,784 (106 disabled regeneration and seed-search tests not
     run). The review of PR 166 (Codex out of usage, a Claude review in its place): two forms more, F7 (an attack's
     target visible to the attacking model: Targeter Optics) and F8 (a cost change's `"limit_for": "unit"`: Sentinel
     Protocols, Veiling Smoke, Brutalis Charge, with D-192's `"uncounted"`), a this_model rule's condition read on its
     own models (Transhuman Strategist's Warlord), Aqullon Optics as three once-per-phase re-rolls, Unstoppable Champion
     once per battle, and Fearsome Assault one roll per enemy unit (2 `D195_*` tests more). Each change reads only a
     field no other record sets, so the identity sets stand. Its second round: Sentinel Protocols' 4+ only once the unit has used the rule this phase (a cost change of its own unit's uses counts as used by its target), and the client words every condition of a grant's attacks; the use's mark is read only by a `"used"` filter naming the rule (no stock record names one) and not by the bot's hashes, so the identity sets still stand. The full `ctest` after them: 4,787 of 4,787.
9. **M179: the chapters' datasheet abilities** (high). With them, `army_problems`' transport capacity reads the
   records' transport spaces (Curse of the Wulfen, Faithful Cenobytes; D-189 section 2). Done: D-196.
   - Rules: 01.05, 01.06-01.07, 09.05-09.07, 13.08-13.09, 14.02, 15.01.01, 15.08-15.11, 18 (transports), 20.02, 21.02,
     22.01, 22.03, 24 (core abilities), 25.04, app 05.04.05, D-149-D-152, D-164-D-167, D-170-D-175, D-180, D-187, D-189,
     D-191-D-195; the texts of the survey's 139 M179 rows: the datasheet and wargear abilities of the ten chapter
     catalogues' own datasheets.
   - Acceptance: every M179 row applied by its record but the ones that wait, each with its reason in D-196
     (`D196_Survey`); each record tested as `AR_<Rule>`; each new form read strictly and played (`D196_*`); every
     record worded by the client (`M169_Cards`); `army_problems` counts a model's transport spaces from the records;
     the coverage reports regenerated; the identity sets against the pre-M179 binary on `main`, the army-rules set
     re-recorded where play changes by design; the full `ctest`.
   - Results: 145 records in `data/rules/imperium_{black_templars,blood_angels,dark_angels,imperial_fists,iron_hands,
     raven_guard,salamanders,space_wolves,ultramarines,white_scars}/` (22, 19, 31, 4, 4, 4, 4, 34, 19 and 4) for 138 of
     the 139 texts (Storm Shield has no key; a datasheet's several abilities or a rule shared by several datasheets
     are records of their own), each tested as `AR_<Rule>` (109 tests), with the forms F1-F10 (D-196 section 2) on the
     records, the parser and the engine (7 `D196_*` tests: the survey row by row, one record per key, the round trip,
     every datasheet ability in play on a unit of its datasheet, and the forms). Force of Untamed Destruction and
     Supreme Commander are the catalogues' Warlord rules (the inert `"warlord_listed"`). `army_problems` counts a
     model's transport spaces from the records (`roster_transport_spaces`, F7; a list is held to the larger of the
     records' count and the datasheet's, so it loads with army rules off too). The play tests found two triggers that
     never reached their rules (F10): an enemy unit's `has_shot` with a destroyed condition but no targets
     (Storm of Vengeance) and a `reads_used` re-read of an enemy-units trigger (Transfixing Gaze). The code review's
     fixes: an own `has_shot` rule doesn't hear enemy shooting, random rosters count the records' transport spaces,
     Driven by Fury's card words, and the larger transport count. Blackwing Mantle's second clause is M176's
     `"uncounted"` (read once main had it). `D148_Reader` counts 1,144 records. The coverage reports regenerated after
     merging main (M178, 490bb038): 10,671 rules, 733 by the engine, 4,564 by records, 5,041 not applied, 195 not in
     play. The identity sets against main after M178 (490bb038, built from its tree b5b87ae9): the thirteen runs at 40
     games and the matrix at 75 with army rules off, and the seven with army rules on, all identical by the SHA-256 of
     their `game` lines (no stock list or random army has a chapter unit); nothing to re-record. The full
     `ctest` (Release, GCC 13): 4,903 of 4,903 (106 disabled regeneration and seed-search tests not run). The review of
     PR 167 (Codex out of usage, a Claude review in its place) found random rosters drawing past a muster's `"at_most"`
     (a second Emperor's Champion, refused only at the end): `random_roster_army` now refuses such a draw; it reads only
     a faction with an `"at_most"` record, so the identity sets stand. No random roster draws an Emperor's Champion
     yet (its datasheet has no list building), so the change waits for that data and has no test of its own.
10. **M180: the allied units** (high). Agents of the Imperium and the Imperial Knights library (ruling 2). With them,
    `army_problems` lets a leader embark where its bodyguard can (Authority of the Inquisition; D-189 section 2). Done:
    D-197.
    - Rules: 01.05, 01.06-01.07, 09.05-09.07, 12.07, 13.08, 14.02-14.03, 15.01-15.02, 15.01.01, 18 (transports), 19.01,
      20, 22.01, 22.03, 24 (core abilities), 25.04, app 05.04.05, app 24.39, D-149-D-154, D-164-D-175, D-180, D-187,
      D-189, D-191-D-196; the texts of the survey's 80 M180 rows: the Agents of the Imperium and Imperial Knights
      library datasheets the twelve Space Marines catalogues offer.
    - Acceptance: every M180 row applied by its record but the ones that wait, each with its reason in D-197
      (`D197_Survey`); each record tested as `AR_<Rule>`; each new form read strictly and played (`D197_*`, the
      `AR_` tests of Cherub, Code Chivalric, Inquisitorial Henchmen and Authority of the Inquisition); every record
      worded by the client (`M169_Cards`); `army_problems` lets a leader with Authority of the Inquisition embark where
      its bodyguard can; the coverage reports regenerated; the identity sets against the pre-M180 binary on `main`, the
      army-rules set re-recorded where play changes by design; the full `ctest`.
    - Results: 81 records in `data/rules/imperium_agents_of_the_imperium/` (43) and
      `data/rules/imperium_imperial_knights_library/` (38), each tested as `AR_<Rule>` (`tests/m180_records_test.cpp`):
      77 of the survey's 80 M180 rows applied, Code Chivalric not in play (the Imperial Knights' army rule, D-173, and
      Canis Rex's wargear copy), Power of the Rosette, Tox-cycler and Thundershock waiting for M181 with their reasons
      (D-197 section 3). The new forms: Command Re-roll for 0CP regardless of its other uses this phase (Cherub,
      Incensor Cherub: `roll_problem`'s `regardless`, `roll_usable`, the window's offer through
      `roll_usable_regardless`), `"not_in_play"` on a wargear ability, the inert hand-written `"limit_listed"`
      (Inquisitorial Henchmen, Navy Bodyguards: BSData's Retinue limit already counts them) and `army_problems` letting
      a leader with Authority of the Inquisition embark where its bodyguard can (`roster_embarks_as_bodyguard`; the
      bot's attach plan never relies on it, so its lists load with army rules off too). Protection Protocols is D-167's
      `"regardless"` with M176's `"uncounted"`, as Blackwing Mantle. `D148_Reader` counts 1,225 records. The coverage
      reports regenerated after merging main (M179, c34ae2ab): 10,671 rules, 733 by the engine, 6,276 by records,
      3,130 not applied, 233 not in play, none stale. The code review's fixes (D-197 section 6): the plain Command
      Re-roll button only when its use is legal, the bot's attach plan counting the list's own transport problems, and
      another faction's rule named as a shared record (the Aeldari's and Drukhari's Invulnerable Saves) "no record yet"
      instead of stale. The identity sets against main after M179 (c34ae2ab; its hashes are M179's d555079a, whose
      tree differs only by a random-roster check no identity run reaches): the thirteen runs at 40 games and the matrix
      at 75 with army rules off, and the seven with army rules on, all identical by the SHA-256 of their `game` lines
      (no stock list or random army has an allied unit of these catalogues); nothing to re-record. The full `ctest`
      (Release, GCC 13): 4,936 of 4,936 (106 disabled regeneration and seed-search tests not run).
11. **M181: the long tail, part 1** (xhigh). The coordinator's ruling of 2026-12-25 split D-178's long tail into M181,
    M181b and M181c (D-198 section 1); this part is the twelve texts that need small forms and three fixes to earlier
    records. Done: D-198.
    - Rules: 01.03.02 (sequencing), 01.05 (rolls), 02.02.01 (modifiers), 04.03, 05.03, 06.02 (mortal wounds), 08.02
      (CP), 10.05-10.06 (Select Targets), 12.03 (Pile In), 12.08 (Consolidate), 13.08-13.09 (cover, hidden), 15.01,
      15.01.01, 22.01, 24.24 (Lone Operative), app 05.04.06, D-149-D-197; the texts of Tactical Focus (D-191), DEVOUT
      PUSH and Singular Will (D-192), Adept of the Omnissiah (D-193), Power of the Rosette, Tox-cycler and Thundershock
      (D-197), and five of the survey's 14 M181 rows (Dead-shot, Spy Network, Selfless Protector, Death Vision of
      Sanguinius, Master of Wolves with Howling Onslaught); the fixes D-192 and D-193 noted for M181: the 39 WHENs
      `["shooting", "fight"]` qualified by the Shooting phase's player, Kraken Rounds and Point-Blank Brutality at the
      Shoot step, and the cost changes that "do not prevent any uses of that stratagem on other units" made
      `"uncounted"`.
    - Acceptance: the twelve texts applied by their records, each tested as `AR_<Rule>` (`tests/m181_records_test.cpp`);
      each new form read strictly and played (`D198_*`); the survey's M181 rows read as this part's five records and
      M181b's nine waiting (`D198_Survey`); every record worded by the client (`M169_Cards`); the 39 WHENs fixed in a
      commit of their own, with the identity runs they change and why recorded apart from the new forms' effect; the
      coverage reports regenerated; the identity sets against the pre-M181 binary on `main`, the army-rules set
      re-recorded where play changes by design; the full `ctest`.
    - Results: 12 records (Tactical Focus in `data/rules/imperium_space_marines/`, DEVOUT PUSH in
      `imperium_black_templars/`, Singular Will in `imperium_dark_angels/`, Adept of the Omnissiah in
      `imperium_iron_hands/`, Death Vision of Sanguinius in `imperium_blood_angels/`, Master of Wolves in
      `imperium_space_wolves/`, Power of the Rosette, Tox-cycler, Dead-shot and Spy Network in
      `imperium_agents_of_the_imperium/`, Thundershock and Selfless Protector in `imperium_imperial_knights_library/`),
      each tested as `AR_<Rule>` (23 tests), with the forms F1-F10 (D-198 section 3, 5 `D198_*` tests). `D148_Reader`
      counts 1,237 records. The three data fixes, each its own commit (D-198 section 5): the 39 WHENs (the nine
      army-rules replays regenerated on purpose: only the WHENs embedded in their initial state change, their steps are
      the same), Kraken Rounds and Point-Blank Brutality at the Shoot step, and four cost changes made `"uncounted"`
      (Beast Handler, the Chaos Space Marines' Protection Protocols, Hypersensory Array, Pouncing Leap; Blackwing
      Mantle's came with M179, the Imperial Knights library's Protection Protocols with M180). Fixes found by the full
      `ctest`: a choice of one option is made without a decision only without `"names"` or `"objectives"` (Singular
      Purpose's enemy unit or objective marker is still its player's choice). The code review's fixes (D-198 section 7):
      a preview of a fight move leaves a random distance's roll pending (D-047's skip and the bot never roll it), Spy
      Network hears its opponent's CP only, DEVOUT PUSH's TARGET refuses a unit with no pile-in target, and Thundershock
      measures "within 6\" of the target unit" from the target as it was targeted (a target the harpoon destroyed still
      counts); the Claude review of the pull request's fix (Codex at its usage limit): a rolled pile-in or consolidation
      committed with no model moved that still can't stand is not made, so the unit is never held at a move it can't
      make; and its second round's: Power of the Rosette heard and resolved for a unit in Strategic Reserves or embarked
      (the third round's fix), and DEVOUT PUSH at an Overrun's additional pile-in move (12.06); and its fourth round's:
      Power of the Rosette's D6 rolled after its unit is destroyed, Selfless Protector's cover by 13.08's every model,
      and a table for each unit refusing "modifiers"; its fifth round found none, and noted the milestone replay
      CLAUDE.md asks for: `tests/replays/m181_devout_push.json` (`D198_Replay`: DEVOUT PUSH, then the pile-in move's
      D3+3" rolled as a step of its own, seed 181; `D095_Closure` checks it paced). The coverage reports regenerated:
      10,671 rules, 733 by the engine, 6,393 by records, 319 hand-written, 2,993 not applied, 233 not in play (from
      6,276, 299 and 3,130); the twelve Space Marines catalogues miss only M181b's texts. The identity sets against the
      pre-M181 binary (M180's head rebased on `main` after M179, 7a3c180c, whose 21 hashes are `main`'s): the thirteen
      runs at 40 games and the matrix at 75 (army rules off) identical, line for line, and `ar_random_*` too;
      `ar_stockA`, `ar_stockB` and `ar_matrix` differ in each game's final `state` hash only (the actions, trace,
      winner, steps and VP of all 155 games the same), from the 39 WHENs alone (the stock lists' records are embedded in
      the state): the M181 binary with the WHENs reverted gives the base's hashes, so the new forms and the other two
      fixes change no game. Re-recorded: `ar_stockA` `42c3398d23671487`, `ar_stockB` `a299bbb9d5a24d29`, `ar_matrix`
      `ac1d4a20f2129f60`. After the code review and bringing in `main` with M181c (c3751d35), the final binary against
      the same base (`main`'s hashes since M179: M180 and M181c changed none): the eighteen other runs identical again,
      and `ar_stockA`, `ar_stockB` and `ar_matrix` give the re-recorded hashes. The soak with army rules on (`--soak 1
      --army-rules 1`): 36 of 36 faction rows drawn and clean, 72 of 72 games clean (house mission and pack), and rerun
      after the review's fixes with the same 72 game lines (last on cb1ff450, the PR review's second round, where the 21
      identity runs were the same again too). The full `ctest` (Release, GCC 13) after the review's fixes and the
      replay: 4,972 of 4,972 (106 disabled regeneration and seed-search tests not run).
11b. **M181b: the long tail, part 2** (xhigh). The third part of D-178's long tail by the coordinator's split of
    2026-12-24 (D-198 section 1): the heavy texts M181 left, and D-192's known limits. Done: D-199.
    - Rules: 01.03.02 (sequencing), 03.02 (set up), 09.07 (Fall Back), 11.02-11.04 (charge targets, the charge move),
      12.09 (End of Fight phase), 15.01, 15.06, 15.07, 15.08, 15.11 (the windows those stratagems close), 18.01-18.02
      (transport capacity, embarking), 19.01 (forming attached units), 20.01-20.04 (strategic reserves, repositioned
      units, ingress), 24.22 (Leader), 24.34 (Support), 25.04 (mustering), D-109, D-112, D-113, D-151, D-154, D-174,
      D-175, D-192 (its known limits (a)-(d)), D-197; the texts of Combat Embarkation (the Space Marines' and the Black
      Templars' Repulsors), Miraculous Savior (the Sanguinor), Primarch of the First Legion (Lion El'Jonson), Acrobatic
      Escape (the Callidus Assassin), Old Greymanes (Grey Hunters), Let Loose the Wolves (Wolf Guard Headtakers),
      Captain of the Honour Guard (Cato Sicarius) and Assigned Agents' DEDICATED TRANSPORT clause (all twelve
      catalogues), and the rows the coverage report still lists as not applied in the twelve catalogues.
    - Scope: each text applied by a record with the smallest new form it needs, read strictly and played, or its reason
      in D-199 (the coordinator's ruling where that leaves batch 4.3 incomplete); D-192's known limits: (a) the window
      Fire Overwatch, Heroic Intervention, Rapid Ingress and Crushing Impact close opened again once their effect is
      resolved, (b) a destroyed WHEN's TARGET read with every filter part of the destroyed unit's last model, (c) the
      client's Stratagems panel reading the open window's moment, (d) Death Begets Vengeance's TARGET as the enemy
      destroyer; a split unit (Old Greymanes, Let Loose the Wolves) and a Leader made Support (Captain of the Honour
      Guard) are list building: format 2's unit, `army_problems`, the scenario, the builder; random rosters, the
      importer and the bot's attach plan stay as they are (the bot's answers to the new decisions are M182's).
    - Acceptance: the texts applied by their records, each tested as `AR_<Rule>` (`tests/m181b_records_test.cpp`); each
      new form read strictly and played (`D199_*`); D-192's limits each tested; every record worded by the client
      (`M169_Cards`); the twelve Space Marines catalogues with nothing "not applied" but D-199's reasons; the coverage
      reports regenerated; a replay of the milestone's flow; the identity sets against the pre-M181b binary on `main`
      (the army-rules set re-recorded where play changes by design, each changed run named with its reason); the soak
      with army rules on (both missions); the full `ctest`.
    - Results: the texts applied by 14 records (D-199 section 1: Combat Embarkation twice, Miraculous Savior, Primarch
      of the First Legion, Acrobatic Escape, Old Greymanes, Let Loose the Wolves, Captain of the Honour Guard, Assigned
      Agents as the inert `"muster_listed"`, and four copies of M178's shared records under the keys the regenerated
      report still listed: The Emperor's Shield, Legendary Tenacity, Iron Father, Healing Balms) and Death Begets
      Vengeance re-read, each tested as `AR_<Rule>` (`tests/m181b_records_test.cpp`), with seven forms (F1-F7: an
      embark of a charge target with new charge targets, a repositioned unit's and a forced arrival, a rule's Fall Back
      move, a set-up engaged with the selected unit, a choice of up to N options, a TARGET that destroyed the WHEN's
      unit, an aura's Feel No Pain) and two list-building forms (LS1 a unit split in Declare Battle Formations, format
      2's unit `"split"`; LS2 a Leader made Support, `roster_role_sheets`); D-192's limits (W1 the window a core
      stratagem's effect closed opens again, W2 a destroyed WHEN's last model for every part that reads models, W3 the
      Stratagems panel reading `window_moment`, and Death Begets Vengeance's TARGET the enemy destroyer), each tested
      (`D199_*`); Cato Sicarius' profile named Leader by the corrections table (`rule_name`). Readings in D-199 section
      5 (Primarch's "up to two" from Wahapedia, Martial Exemplar's re-rolls mandatory by D-195, the Callidus
      repositioned and not destroyed at the end of battle round 3). The coverage reports regenerated: 10,671 rules, 733
      by the engine, 6,435 by records, 339 hand-written, 2,931 not applied, 233 not in play (from 6,393, 319 and 2,993);
      the twelve Space Marines catalogues have nothing "not applied". The code review fixed six findings (an army
      rule's muster refusal, option sets in `strip_ended_grants` and a rule_used trigger, a split unit's formation, three
      stale counts). Replays: `tests/replays/m181b_primarch.json` (`D199_Replay`: Primarch's choice of two, then
      Mist-wreathed Shadow Realms and the Lion's ingress move in battle round 1, seed 1812; format 9), every other replay
      byte for byte the same. Saves and replays are format 9 (the second review's finding, PR 171: a window opened again
      is recorded, and formats 3 to 8 decline it, so `m110_reserves.json`, which meets one at its last step, and older
      saves play as they did; `D199_Format`), and a save of format 8 or older taken while a core stratagem's effect is
      resolved loads (the third review's finding). The identity sets against `main` (7e9f887b, M181's hashes): the first pass
      found `reopen_window` left in the game over state when Fire Overwatch's snap shooting ends the game (five runs'
      final state hashes), fixed in `end_game` with a test; on the final binary all 21 runs identical, line for line
      (`/mnt/project-files/handoffs/m181b_identity/final_bea4e00d.txt`). The soak with army rules on (`--soak 1 --army-rules 1`, both missions): 36 of 36 faction rows drawn and clean, 72 of
      72 games clean; 12 games differ from M181's soak, each with an army whose catalogue gained M181b's records
      (Assigned Agents in every Imperium catalogue, the chapters' new records), every one clean. The full `ctest` (Release, GCC 13) on the final commit:
      5,007 of 5,007 (108 disabled regeneration and seed-search tests not run; the two bot games' file checks, which
      compare a format-9 game with a format-8 file, rerun after their fix).
11c. **M181c: the last datasheets' list building** (high; the third part of M181, by the coordinator's split of
    2026-12-24: M181 the small forms and data fixes, M181b the heavy texts, M181c the datasheets). Done: D-200.
    - Rules: 02.06-02.07 (unit composition, wargear options), 25.01-25.04 (mustering: points, copy limits, allies),
      D-079, D-138, D-146, D-172, D-179 (the fetch tool's list reader and its passes), D-178 ruling 3 (the ten Chaos
      Space Marines datasheets), D-195 section 1 (its five rows that wait for data).
    - Scope: list building for every datasheet of the twelve Space Marines catalogues that loads and has none (the
      allied Agents of the Imperium and Imperial Knights library datasheets included, the Crucible excepted), and the
      ten Chaos Space Marines ones of D-178's ruling 3; each BSData form the fetch tool needs read in a third pass that
      runs only for a datasheet the first two passes can't read, so every datasheet that had list building reads
      exactly as before, and each form reads a legal subset of the options, never wider (D-179's rule); a footprint for
      the Drop Pod and the Invader ATVs from a source, or a data absence (never a guess); D-195's five rows written as
      records once their datasheets load, or each its reason; the coverage reports regenerated.
    - Acceptance: each form tested on synthetic BSData (`D200_*` in `tools/test_fetch_bsdata.py`); the engine's new
      list-building field read strictly and costed (`D200_*` in `tests/m181c_datasheets_test.cpp`); `git diff` of
      `data/units/` shows no list building that existed before changed; the coverage reports regenerated
      (`D137_Datasheets`, `D139_RosterData`, `D147_ArmyRulesReport`, `D178_Survey`); the identity sets against the
      pre-M181c binary on `main`; the soak with army rules on; the full `ctest`.
    - Results: the fetch tool's third pass (D-200 section 1: two copy limits, a bracket of two counts, allied points,
      an upgrade a detachment shows, a model type's minimum set, a required part with points, an entry that removes a
      slot, weapons counted by name, each tested as `D200_*` on synthetic BSData, 10 tests) gives 42 more datasheets
      that load list building (44 files): 1,003 of 1,086 load, 781 with list building (739 before); no list building
      that existed before changed (checked file by file); Wahapedia's cross-check 777 agree and the same 3 differ, an
      allied unit's points checked against the Agents of the Imperium's allied block. The engine reads an allied
      unit's points in another catalogue's army (`ListBuilding::allied`, `"allied_points"`, `unit_points(...,
      army_catalogue)`; the self-review found the reserves limit pricing it at its own catalogue's points, fixed). 31
      of the scope's datasheets keep their reason (D-200 section 5, for M183's review); the Drop Pod and the Invader
      ATVs stay data absences (no sourced footprint); D-195's five rows still wait (section 4: Cluster Bombs' smallest
      form is an inventory key for an entry ability, M182 or M183). The soak with army rules on found every game with a
      Space Marines army throwing once a Combat Doctrine was active (M178's doctrines, read by Explosives' range):
      fixed (section 6, `D200_Doctrines`); then 36 of 36 rows clean, 72 games clean. Both identity sets identical to
      the pre-M181c binary on `main` (21 runs). The full `ctest` after merging M179: 4,910 of 4,910 passed (Release, GCC 13).
11d. **M181d: the last 31 datasheets and wargear abilities** (high; the coordinator's milestone of 2026-12-26, for
    batch 4.3's "every datasheet ... has list building"). Decision: D-203.
    - Rules: 02.06-02.07, 25.01-25.04, D-079, D-138, D-179, D-200 (the list reader's passes), D-200 sections 4 and 5.
    - Scope: part 1 (its own pull request, first, because other factions' surveys need it): an ability on non-weapon
      wargear keyed in the rules inventory and attached to its bearers, for a wargear option a model's loadout took
      and for required wargear a model type carries (BSData's entries that are no weapon), for every catalogue; with
      it Thunderhawk Cluster Bombs' record (D-200 section 4). Part 2: list building for the 31 datasheets D-200
      section 5 left without it, each form read in a fifth pass that runs only for a datasheet the first four can't
      read (D-179's rule: a legal subset of the options, never wider; every datasheet that builds reads as before), a
      sourced footprint for the Drop Pod and the Invader ATVs or a data absence (never a guess), the records of the
      wargear abilities part 1 shows and of the rules the newly loading datasheets bring, or each its reason.
    - Acceptance: the inventory's new key and its bearers tested (`D203_*`, `AR_ThunderhawkClusterBombs`); each fifth
      pass form tested on synthetic BSData (`D203_*` in `tools/test_fetch_bsdata.py`); `git diff` of `data/units/`
      shows no list building that existed before changed; the coverage reports regenerated; the identity sets; the
      soak with army rules on; the full `ctest`.
    - Results: part 1 (PR 183, D-203 sections 1-3); part 2 (D-203 sections 4-7): all 31 datasheets build (two
      of them by M185's fourth pass, which merged first) and 8 of other catalogues, no earlier list building changed, the Soul Grinders' shared surcharge, the Drop Pod loads
      with its three records, five more wargear records; the Invader ATVs and the Immolator stay data absences.
12. **M182: the client and the bot** (xhigh). Words for every new case, the doctrines and psychic levels in the client,
    the bot's answers to the new decisions, and the chooser's budget (ruling 6); the builder's attach picker reading
    `roster_bodyguards` (D-189 section 3); the Pile In decision weighed by the chooser (D-198 section 4: a pile_in_step
    stratagem such as DEVOUT PUSH).
    - **M182a: the client half** (the coordinator's split of 2026-12-25; D-201). Results: a choice's options in words
      (a set of options joined, "choose up to N", no record's JSON in a nameless option, core's event label too), an
      allied unit's price and a split's division in the builder, Combat Doctrines (the unit's, with their lifetime;
      the side's in the Stratagems panel) and psychic levels in the datasheet window, the selected unit's panel and
      the army list, the "Attached to" control reading the roster's roles and bodyguards (`leading_sheets`), and M183's
      check of the client's claims brought forward (D-201 section 5: keyword help, Fire Overwatch's and four other
      core stratagem cards, the army-rules-off notice and coverage line, the pack's deployment order, a fight on death
      that stays with its unit). Not done: the 744 batch 4.3 cards read against their sources (stopped by the usage
      limit; M183's).
12b. **M182b: the bot for batch 4.3** (xhigh; the bot half of M182, by the coordinator's split of 2026-12-25: M182a the
    client, M182b the bot). Done: D-202.
    - Rules: 12.03, 12.08, 15.09, 18.04, app 18.06, 19.01, 20.04, 21.02, 25.04, D-156 (the chooser), D-162, D-176, D-186,
      D-187-D-199 (batch 4.3's decisions), ruling 6 (the bot's time at Strike Force).
    - Scope: the bot's answers to batch 4.3's new decisions (D-176's pattern: a positional decision of a rule gets its
      answer in `normal/rule_answers.hpp` or `rule_positions.hpp`, never code keyed on a rule's name), the Pile In
      decision weighed by the chooser (D-198 section 4), the chooser's playouts bounded by a budget so the bot uses no
      fewer rules (ruling 6), and the attach plan with a Leader made Support (D-199); `src/client_2d` is M182a's.
    - Acceptance: each answer tested with its key on and off (`M182b_*` in `tests/ai/m182b_*_test.cpp`); a stall found
      fixed with a test; both identity sets identical with the new keys at 0, the army-rules runs re-recorded at the
      defaults with the reasons; the soak with army rules on; the full `ctest`.
    - Results: see D-202 (sections 5 and 6); the Combat Doctrines answers in a follow-up pull request (section 2b).
13. **M183: the review** (high). Coverage, a game with each of the 35 detachments, the soak, the reader re-measured,
    batch 4.4 (Necrons) proposed. With them (the coordinator's ruling of 2026-12-20, after a playtest found the
    builder's Phase 3 labels still saying "not implemented yet"): a check that the client's player-facing text (the
    builder's labels and tooltips, the add-unit rows, the pre-game notice, the datasheet window and the Stratagems
    panel) says what the engine applies, each claim read against the rules inventory and the records in play, every
    stale one fixed or listed in the review.
    - **Done: D-209**, the review `docs/dev/reviews/2026-12-26_phase4_batch43_review.md`. Batch 4.4 not proposed (M184
      planned and running, the coordinator's note of 2026-12-26). The 636 records of the fourteen catalogues read card
      by card against their source texts: the records right, about twenty generic phrases of the card words dropping or
      inverting a condition the record holds (an objective range of "none" read "within range", a nested "none of", a
      save against Psychic Attacks read as the unit's weapons, Guilliman's "must be your Warlord" read "cannot", a
      stratagem effect's own condition and trigger, ...), each fixed once in `stratagem_picks.cpp` and tested
      (`D209_Cards`). The coverage regenerated unchanged (nothing not applied in the twelve catalogues), the 35
      detachments' 70 games of the bug hunt cited and 35 more played on PR 191's bot (all clean), the soak with army
      rules on (36 of 36 on each mission), the decision times on those games (slowest 15.5 s for the Space Marines), the reader re-measured (`--as-of m182`: Space Marines 16.8% drafted whole, 9 of 12 right:
      no drafting tool), the client's claims since D-201 re-read. Open (the review's section 6): cosmetic card words,
      Stand Unyielding's objective selection, the last datasheets (PR 183's thread).

The milestone count is an estimate: M171's survey may move texts between milestones, as M157 did. M171's survey
(D-178) split M174 into M174 and M174b and gave the rows their record milestones; texts per record milestone: M175
92, M176 91, M177 66, M178 118, M179 139, M180 80, M181 14.

**Done when** (batch 4.3), for Space Marines with the chapters, by the roadmap's "a faction is done when":
- every datasheet of the twelve catalogues loads (Crucible excepted) and has list building, and every datasheet
  ability, army rule, detachment rule, enhancement and stratagem they offer is applied, by a record or a hand-written
  rule, and tested, the allied units' rules included (ruling 2);
- with army rules on, a bot-against-bot game with each of the 35 detachments runs to the end clean, and the soak with
  army rules on stays clean for every faction;
- with army rules off every game plays byte for byte as before (the identity set), and the army-rules identity set is
  re-recorded where play changes by design;
- the coverage table shows nothing "not applied" in the twelve catalogues but the Crucible and the rules not in play;
- the review has proposed batch 4.4.

Risks (the review's section 7.5): volume like batch 4.2's; Combat Doctrines touch about 47 texts, so M173 is on the
critical path; twelve catalogues sharing records but with per-catalogue muster checks; the bot's time at Strike Force;
BSData and Wahapedia texts differ in places; eight hulls need the user's spot-check; build time and disk.

### Batch 4.5: Astra Militarum (M200 onwards)

Astra Militarum is fourth in the user's faction order (2026-12-08). The coordinator started it alongside batch 4.4
(Necrons, M184 onwards) and the Knights (M220 onwards) on 2026-12-25, after the user asked for as much work in parallel
as possible; batch 4.5 has milestones M200-M219 and decisions D-230-D-249. It keeps batch 4.3's way of working (records
written by hand, each milestone with its full section here when it starts, `AR_<Rule>_*` tests, a replay where play
changes, the full `ctest` and both identity sets, a PR merged after Codex's review), with several threads at once: each
record milestone writes its own files in `data/rules/imperium_astra_militarum/` and its own test file, and regenerates
the coverage report rather than merging it.

1. **M200: the survey and the design of batch 4.5** (high, plan mode). ✅ Done: D-230; the design approved by the
   coordinator on 2026-12-26 with five rulings (D-230 section 5: the split and parallel threads; Orders a new form
   beside Combat Doctrines; the Aegis Defence Line out with the z axis if no 2D reading; PF1 built by M201 for every
   faction and WG1 taken from M181d; the own decisions accepted, the footprints read through search summaries in with
   their sources for the user's spot-check).
   - Acceptance: the survey in `docs/dev/coverage/batch45_survey.{md,json}` (`D230_Survey`: every rule not applied in
     the catalogue has a row), the vocabulary in D-230 section 2, the Crucible's three records (`D230_Crucible`) with
     the coverage report regenerated; the full `ctest`.
   - Results: 260 texts (313 keys): 182 not applied in the inventory, 40 of the 31 datasheets that don't load (X7), 16
     BSData profiles the fetch tool skips (13 Orders lines and Hero of Hades Hive's three, X9) and 22 abilities on
     non-weapon wargear (X10); 159 need no case of an engine milestone or the long tail; texts needing each engine
     milestone's cases M202 48, M203 30, M204 19; records by milestone M200 3, M201 10, M205 60, M206 51, M207 48,
     M208 32, M209 49, M210 7 (ten detachment texts moved from M205 to M208 with four new cases, CN5, AT4, MU1 and
     EM1, when M205's drafts found that no form expresses them whole: D-230 section 6).
2. **M201: the datasheets** (high, D-231). Footprints for the 25 hulls with a source (Leman Russ, Baneblade, Chimera
   chassis, Taurox; the rest stay data absences), list building for the 16 that load without it, the fetch tool reading
   the BSData profile types it skips for every faction (PF1: "Orders", "Hero of Hades Hive", Necrons' "C'tan Powers"
   and "Triarch Abilities", ...), WG1 (abilities on non-weapon wargear) taken from M181d, the X5 corrections, the
   Crucible's newly keyed rows. ✅ Done: D-231, in three pull requests.
   - Results: four hull kits (Leman Russ, Baneblade, Chimera, Taurox) from forum measurements, for the user's
     spot-check; 13 of the 16 have list building (the Bullgryn Squad by M181d; the Crucible's three stay out); PF1 for
     every faction; 35 records for the keys this added to finished catalogues; the survey's row 261 added.
3. **M202: Orders** (xhigh, D-232). OR1-OR4 on test-only records; the client's words and the bot's issuing.
   - Acceptance: every Orders form read strictly with its refusals and played on test-only records (`D232_*`,
     `tests/data/rules/d232_*.json`), the JSON round trips, each form worded without raw JSON (`M153_Cards`,
     `M169_Cards`), the bot's issuing (`D232_Bot`) and the identity set unchanged; the full `ctest`.
   - Results: an Order is a definition beside D-180's doctrines (OR1), an OFFICER's allowance and the `issue_order` step
     (OR2), the blocks that change issuing (OR3) and an Order's lasting (OR4); the bot's `orders` key on; every
     identity set line as before; M207's handoff in the project files.
4. **M203: conditions, attacks and stratagems** (xhigh, D-233). CV1, CN4, CN5, AT3, AT4, ST3, MD1, GR1, MU1. ✅ Done: D-233;
   the forms on test-only records (`tests/data/rules/d233_*.json`, `D233_*`), with the Necrons' and the Knights'
   variants that cost little (D-233 section 9 names those left to their milestones); no shipped record uses them.
5. **M204: death, transports and rolls** (xhigh, D-234). SD1, DD1, FD1, EM1, AR1, RS1. ✅ Done: D-234; the forms on test-only
   records (`D234_*`), with the Necrons' and Knights' Deadly Demise stratagems; Concussive Wave and ANIMALISTIC RAGE left
   to their records' milestones (D-234 sections 2 and 6).
6. **M205: the detachments' records** (high, D-235). The 60 detachment texts with no new case (eleven detachments).
   - Acceptance: one record per row (`AR_<Rule>` each, `D235_Survey`: every M205 row's key reads as a record), the
     coverage report regenerated; the full `ctest`.
   - Results: 60 records in `data/rules/imperium_astra_militarum/` (6 detachment rules, 18 enhancements, 36
     stratagems; the Siege Regiment's Stealth the inert `"core_definition"`, BSData's rule shared with two other
     catalogues), no new form; own decisions in D-235 section 2.
7. **M206: the datasheets' and army rules' records** (high, D-236). The 51 texts with no new case.
   - Acceptance: one record per row (`AR_<Rule>` each, `D236_Survey`: every M206 row's key reads as a record), the
     coverage report regenerated; the full `ctest`.
   - Results: 51 records in `data/rules/imperium_astra_militarum/` for 50 texts (3 army rules with Signal Flares'
     Designation Force copy, 46 datasheet abilities, the Engine Speaker); four forms (a triggered core ability of the
     unit for its entry's lifetime, Covert Stealth Team; a model_destroyed rule of friendly units measured to where the
     model was, Vengeance for the Omnissiah; a selected model's name, Omnissiah's Blessing with Engine
     Speaker; "this unit" measured whole, Cadia Stands! and Screening Line); Airborne Insertion moved to M208 with EM1 (D-236 section 3); own decisions in D-236 section 4.
8. ✅ Done. **M207: the Orders records** (high, D-237). The 48 rows of OR1-OR4 (after M202; the Orders lines after M201; 4
   rows after M203).
   - Acceptance: one record per row (`AR_<Rule>` each, `D237_Survey`: every M207 row's key reads as a record), the small
     forms they need with their refusals (`D237_Forms`), a replay with an Order issued and used, the coverage report
     regenerated; the full `ctest`, the identity set, the soak with army rules on.
   - Results: 48 records in `data/rules/imperium_astra_militarum/` (Voice of Command, 10 Orders lines, 10 datasheet and 4
     wargear abilities, 3 detachment rules, 11 enhancements, 9 stratagems), the forms of D-237 section 2, M205's ORDER THE
     ADVANCE corrected to target Command Squads, and one engine order fixed: a window set aside for a rule waits for the
     shooting or the surge move the rule allowed; `tests/replays/m207_orders.json`. The Leman Russ and Rogal Dorn
     Commanders' Orders line is M209's.
9. ✅ Done. **M208: the records of M203's and M204's cases** (high, D-238). 33 rows (Airborne Insertion from M206, D-236).
   - Acceptance: one record per row (`AR_<Rule>` each, `D238_Survey`: every M208 row's key reads as a record), the small
     forms they need with their refusals (`D238_Forms`), a replay, the coverage report regenerated; the full `ctest`, the
     identity set, the soak with army rules on.
   - Results: 33 records in `data/rules/imperium_astra_militarum/` (2 for Embarking, 7 datasheet abilities, 6 detachment
     rules, 7 enhancements, 11 stratagems), the forms of D-238 section 2, and the benefit of cover judged again as attacks
     set aside for a window begin (STALWART PROTECTOR); `tests/replays/m208_hasty_extraction.json`. Playing the records
     closed three gaps in M204's forms before it merged (D-234 section 8).
10. ✅ Done. **M213: transport capacities** (high, D-243). By the coordinator's ruling of 2026-12-26: its own small milestone,
    after the pull requests queued then and before M209. 25 datasheets of fourteen factions have a transport capacity our
    block (D-113, D-139, D-211) can't hold, so it is display text (`"transport_text"`): no unit can embark, and a
    DEDICATED TRANSPORT (marked *) can't be in a legal list (18.01). 21 of them load:
    - wording the reader doesn't know (a typo, "the", a datasheet's name or its singular as a keyword, a second pool
      with costs): Chaos Land Raider (Chaos Space Marines; Emperor's Children), Chaos Rhino* (Emperor's Children),
      Sororitas Rhino*, Stormraven Gunship (Grey Knights), Kapricus Carrier*, Gorkanaut, Morkanaut, Hunta Rig, Kill Rig;
    - one of several keyword sets, or of several named units: Inquisitorial Chimera*, Taurox Prime*, Archaeopter
      Transvector, Thunderhawk Gunship, Ynnari Raider*, Ynnari Venom*;
    - an exclusion with exceptions: Falcon, Wave Serpent*;
    - a condition on W: Hierophant, Tyrannocyte*; one load or another: Tyrannocyte*, Orion Assault Dropship.

    Four don't load for want of a footprint: Immolator*, Skorpius Dunerider*, Manta, Tidewall Shieldline.
    - Acceptance: each of the 21 has a `"transport"` block, or its reason in D-243; the first two of the four are read
      by the same forms; embarking (18.01) tested in the muster checks and in play for each new form, the failure cases
      too; a legal list with each DEDICATED TRANSPORT; Rapid Deployment's shock disembark tested through play; no
      capacity read before changes; the coverage reports regenerated; the full `ctest` and both identity sets.
    - Results: 23 of the 25 have a block (all 21 that load, the Immolator and the Skorpius Dunerider); the Manta and the
      Tidewall Shieldline keep their text (D-243 section 4). The block's four new fields, read in one place by the army
      checks and in play (`core/model/transport_rules.hpp`), and a datasheet's name read in a cost. Eight of the nine DEDICATED TRANSPORTs can be mustered with a unit aboard; the Kapricus Carrier needs its
      split (its faction's batch). Rapid Deployment is played.
11. ✅ Done. **M209: the records M201 brings in** (high, D-239). The tanks' abilities and the wargear abilities, 50 rows
    (16 after M202-M204).
    - Acceptance: one record per row whose datasheet loads (`AR_<Rule>` each, `D239_Survey`), the others named with their
      reason; the small forms they need with their refusals (`D239_Forms`); Calm Under Fire played with the Leman Russ
      Commander's own Orders line; a replay; the coverage report regenerated; the full `ctest`, the identity set, the soak
      with army rules on.
    - Results: 42 records in `data/rules/imperium_astra_militarum/` for 39 rows (the hulls', the TRANSPORTs' and the
      wargear's abilities, two Crucible Orders lines not in play), the seven forms of D-239 section 2;
      `tests/replays/m209_tremor_quake.json`. Ten rows wait for a hull without a sourced footprint (Rogal Dorns, Cyclops,
      Hippogriff, Centaur RSV, Aegis Defence Line) and Brute Shield for its option, which the fetch tool drops.
12. ✅ Done. **M210: the long tail** (xhigh, D-240). Loyal Protector, Unit Composition, Callous Sacrifice, the Deathstrike,
    the Aegis Defence Line.
    - Acceptance: one record per row a 2D form fits (`AR_<Rule>` each, `D240_Survey`), the Aegis Defence Line built or ruled
      out with its reason; the new forms with their refusals (`D240_Forms`), the joining form shared with the Necrons'
      retinues (D-210's ruling 4); the army checks, the builder, random rosters and the bot's attach plan with a joined unit
      and two Leader units; a replay; the coverage report regenerated; the full `ctest`, both identity sets, the soak with
      army rules on.
    - Results: five records, and the catalogue's last rules "not applied" are applied. A unit that joins another
      (`UnitJoin`), more than one Leader unit (`LeaderLimit`), enemy units targeted while engaged and dice counted per wound
      lost, a target marker placed and moved, and [PLASMA WARHEAD], with which the Deathstrike loads;
      `tests/replays/m210_long_tail.json`. The Aegis Defence Line is out with the z axis (D-240 section 6).
13. **M211: the client and the bot** (xhigh). D-176's pattern for batch 4.5's forms. Split by the coordinator's ruling of
    2026-12-28, as M182 was:
    - ✅ Done. **M211a: the bot** (D-241). Acceptance: the Deathstrike's marker, missile and move, M203's attack facts in
      the odds, a stratagem that unlocks targets weighed with its shot, each behind a key (`D241_*`), and the soak's known
      fallbacks fixed; the full `ctest`, the identity set with army rules off unchanged, the soak with army rules on.
      Results: `target_marker`, `attack_facts` and `unlock_targets`, all on; no fallback left in the soak.
    - ✅ Done. **M211b: the client** (D-244). Acceptance: every card of the batch read against its text (D-209's way) and the
      misreadings fixed; Orders in the datasheet window and the sidebar; the target marker's 6" and the units in it, our own
      too, on the board and in the forecast; a Loyal Protector joined to a COMMAND SQUAD as it is added; the player-facing
      claims checked (D-201 section 5).
      Results: 242 cards read, 25 phrases fixed (other factions' cards too); eight OFFICERs' Orders records corrected (an
      attached OFFICER's Orders are its own model's) and four replays regenerated on purpose; issuing an Order has its own
      panel; the missile's circle and forecast name our own units as losses; `D244_*`, `M211b_*`.
14. ✅ Done. **M212: the review** (high, D-242). D-177's pattern. No batch proposed: 4.4 (Necrons) and 4.6 (the Knights) are
    planned and paused.
    - Acceptance: the coverage regenerated and unchanged; a bot game with each of the eleven detachments on both missions
      and the soak, with army rules on, clean; the bot's decision times; the reader re-measured; every record swept for a
      rule that belongs to one model; the open items in one place.
    - Results: `docs/dev/reviews/2026-12-28_phase4_batch45_review.md`. One record corrected (Syll'esske's Delightful
      Agonies, `AR_DelightfulAgonies`); the bot issues its Orders before it weighs a Command phase's other rules, instead
      of weighing them again for each OFFICER (`D242_Orders`); a passenger that must disembark with no legal spot stays
      aboard instead of asking for ever (`AR_AerialSeeding`). Next: M214, the bot's waiting time.

M201-M206 can run at once; M207-M210 start as what they need merges (D-230 section 3).

**Done when** (batch 4.5), by the roadmap's "a faction is done when": every Astra Militarum datasheet loads (Crucible
excepted, and those whose kit has no sourced footprint, named in the review) and has list building; every rule it
offers is applied by a record or a hand-written rule and tested; a bot-against-bot game with each of the eleven
detachments runs clean with army rules on, and the soak stays clean; with army rules off every game plays byte for byte
as before; the coverage table shows nothing "not applied" in the catalogue but the Crucible and the rules not in play.

---

### M214: the bot's waiting time (D-245) ✅ Done

From M212's review (D-242 section 6), the coordinator's ruling of 2026-12-28: its own small milestone, run before M189. In
the review's 22 Astra Militarum games at 2,000 points the bot spent 47% of its thinking on reaction windows it then
declined, single waits up to 33 seconds. Bot only (xhigh, no plan mode; the brief is `m214_prompt.md` in the project's
handoffs).

**Scope.** The chooser (D-156) stops spending playouts where nothing can gain: a window whose answers can't change anything
before they end, work repeated across the windows of one moment, a playout that is slow for no reason. A window is skipped
only when nothing in it can gain. No tighter `chooser_budget` (it would cut the windows the bot takes too).

**Done when:** the same 22 games measured with the old and the new bot, showing the waiting saved; the bot plays no worse
(the same decisions, or head to head with army rules on a difference within chance); with army rules off every game byte for
byte as before (the identity set); tests `D245_*`; the full `ctest`.

**Results** (D-245): the 22 games play the same 21,728 decisions, and the bot thinks for 7.5 minutes in them instead of 102:
the longest single wait 1.7 s instead of 32.8, 8 waits over a second instead of 1,416, one side's thinking in a battle round
typically 1.7 s instead of 16.4. No window is skipped and nothing weighed was cut: the simulated turns read the army rules
through an index, remember who sees whom and where big bases meet, and list only the answers they use. Next: M189.

---

### Batch 4.4: Necrons (M184 onwards)

Started by the coordinator on 2026-12-26, early (before M183's review), at the user's ask to run as much as possible in
parallel: Necrons are third in the user's faction order (2026-12-08). Batch 4.5 (Astra Militarum, M200 onwards) and the
Knights' batch (M220 onwards) run beside it; the forms more than one needs are built once (D-210 section 4: Astra
Militarum's M201 reads the profile types BSData's fetch skips, M203 and M204 build the half range, a rule's shooting at
another unit and Deadly Demise's changes). The batch keeps 4.3's way of working (batch mode, own decisions marked, D-210
onwards; records by hand, `AR_<Rule>_*` tests, a replay where play changes, the full `ctest` and both identity sets, a
PR merged after Codex's review), with one change by the coordinator's ruling 1 of 2026-12-26: **each engine milestone
writes its own rows' records** (D-210 section 3).

1. **M184: the survey and the design of batch 4.4** (high, plan mode). ✅ Done: D-210; the design approved by the
   coordinator on 2026-12-26 with four rulings.
   - Acceptance: the survey in `docs/dev/coverage/batch44_survey.{md,json}`, a row per text with its cases and record
     milestone, `D210_Survey` checking every rule not applied in the Necrons catalogue has one; the vocabulary in D-210
     section 2; the Crucible's record (`D210_Crucible`) with the coverage report regenerated; the full `ctest`.
   - Results: 201 texts (203 keys), 6 texts of the 3 datasheets that don't load (X7), the 4 Necrodermal Bindings
     (Wahapedia's) and The Silent King's 3 Triarch Abilities (BSData's skipped profiles): 214 rows, 209 keys; 133 need
     no new case; records by milestone M184 1, M185 5, M186 69, M187 58, M188 10, M189 15, M190 16, M191 14, M192 11,
     M193 6, M194 9; after M187 handed back four rows (D-210 own decision 8): M185 6, M187 53, M189 16, M192 12, M193 8 (a fifth,
     Multi-threat Eliminator, at M187's review: LT19).
2. **M185: the datasheets** (high, D-211). Footprints for the Convergence of Dominion, Seraptek Heavy Construct and
   Triarch Stalker (or data absences), list building for the 17 non-Crucible datasheets without it, the Crypteks'
   Support and the Overlord's Leader conditions, the Night Scythe's and Ghost Ark's capacities, the Transcendent C'tan's
   enhancement bar, TRIARCH on the Triarch Praetorians, the four Necrodermal Bindings into the catalogue (a sourced
   correction), and the 6 rows that need only them (Weapon Sentinels' unit built: X13). ✅ Done: D-211; the Triarch
   Stalker's footprint (the other two data absences), 21 datasheets with list building by the fetch tool's fourth pass
   (18 Necrons), the two transport forms, the C'tan's bar as a record, and the six records.
3. **M186: the detachments' texts with no new case** (high, D-212): 69 rows (the four army rules left and eleven
   detachments; Pantheon of Woe's are all engine milestones'), and `load_rule_records` rejecting trailing content (the
   coordinator's ruling 5). ✅ Done: D-212; 69 records, each tested as `AR_<Rule>`, `D212_Survey` and `D212_Loader`.
4. **M187: the datasheets' texts with no new case** (high, D-213): 53 rows (five handed back, D-210 own decision 8); done: 53 records (55
   keys), each tested in play (`tests/m187_necrons_abilities_{1..5}_test.cpp`, `D213_Survey`), no engine change.
5. **M188: Reanimation Protocols and heals** (xhigh, D-214): RP1-RP3, HL1, SM1 and their 10 rows. ✅ Done: D-214; 11
   records (the survey's eleventh row is M181d's Nanoscarab Projector), each tested in play as `AR_<Rule>`, the forms as
   `D214_*` (`tests/m188_necrons_reanimation_test.cpp`).
6. **M189: conditions, choices and costs** (xhigh, D-215): CN6-CN8, CN10-CN14, CH2, MS1 and their 16 rows.
7. **M190: Pantheon of Woe, the Power Matrix and the Eternity Gate** (xhigh, D-216): UN1-UN4, AU1, PM1, EG1-EG3, LT17
   and their 16 rows (needs M188 for one row, M185 for the bindings).
8. **M191: stratagems and triggers** (xhigh, D-217): ST4-ST12, ST14, CN9 and their 14 rows (five rows need M188 or M190).
9. **M192: selections, moves and rolls** (xhigh, D-218): SL1, MV6-MV12, RL1, RL3, CH1 and their 12 rows.
10. **M193: the long tail** (xhigh, D-219): LT13-LT16 (LT13 with Astra Militarum's Loyal Protector, whichever comes
    first), LT18, LT19 and their 8 rows.
11. **M194: the C'tan Powers and the rows on Astra Militarum's forms** (high, D-220): CH3, AU2 and 9 rows (the 3 Triarch
    Abilities among them), once M201, M203 and M204 are in.
12. **M195: the client and the bot** (xhigh, D-221), D-176's pattern.
13. **M196: the review** (high, D-222), D-177's pattern.

Threads start as usage allows (the coordinator's ruling 1): M184 and M186 in M184's thread, M187 first, then M185, M188
and M189; M190-M192 once M188 is in; M193 and M194 last.

**Done when** (batch 4.4), for Necrons, by the roadmap's "a faction is done when": every datasheet of the catalogue
loads (Crucible excepted) and has list building, and every rule it offers is applied by a record or a hand-written rule,
and tested; with army rules on, a bot-against-bot game with each of the 12 detachments runs to the end clean and the
soak stays clean; with army rules off every game plays byte for byte as before; the coverage table shows nothing "not
applied" in the catalogue but the Crucible; the review has proposed the next batch.

---

### M156b: the bot's objective play after the second playtest (D-182)

From the user's second playtest against the bot (2026-12-20: "the bots are 100% better than before ... be careful not to
ruin them"), the coordinator's thread, outside batch 4.3 (bot, arena and tests only). The user approved four fixes:
keep a cheap unit on home when holding it is worth VP, Burden of Trust's guards named far from their objectives, cards
that score where a unit stands (Beacon), and shooting units charging (Havocs) or units idle all game.

**Scope.** Four `MoveWeights` keys, each changing nothing outside a mission-pack game's cards: `card_picks` (a card's
selection by the scoring forecast of each answer), `card_positions` (the move score's VP for the cards that count units
by where they stand), `hold_denial` (the army plan's area sets count the VP an area denies the opponent) and
`shooter_charge` (a unit whose shooting is worth more than its fighting charges only when the charge pays more); the
arena's per-game line ends with " vp a/b".

**Done when:** each key measured alone against the current bot, paired by seed, on random Chaos Space Marines against
Tyranids rosters at Strike Force on the mission pack (400 games each), and kept on only where it measured better
(D-182's table; the coordinator's rule: measurably more wins, not noticeably slower); the identity set unchanged; the
mission-pack bot-game replay (M134) pinned with `wh40k::test::without_d182`; the full `ctest` green.

### Speed-up: undo and the bot's slow decisions (D-184)

From the code review of 2026-12-22 (undo replayed the whole game, about 1 s late in a 2,000-point game; the bot's
slowest decision 12.6 s) and the user's ask the same day to do the bigger fixes. Outside batch 4.3: client logic, core
queries and `core::Match::rewind` only; no rule, action, event, state field or file format changes.

**Scope.** Undo rewinds from a checkpoint the session keeps every 32 steps; the army-rule queries skip work whose answer
can't matter (objective control's range first, a conditional grant read once per unit, an aura's conditional source
after its range, effects with no block of interest not read). M182's chooser budget stays M182's.

**Done when:** every undo gives the game a rebuild from the initial state gives (`D184_Undo`); the bot's decisions
identical before and after (the identity set and army-rules runs, D-184 section 4); the full `ctest` green.

### M156c: the bot judged by how it plays: home holding and shooting units on (D-186)

From the user's ruling of 2026-12-22 ("it doesn't matter if it doesn't win more games, as long as it visually plays
better and is better to play against"), the coordinator's thread (bot, arena and tests only).

**Scope.** D-182's `hold_denial` and `shooter_charge` on by default after looking at what each does in the user's
exported game; the charge step's reason names a unit `shooter_charge` keeps back; the new standard for bot changes
recorded (D-186: judged by play, the arena a guard against clearly weaker or slower).

**Done when:** the user's game replayed with the keys off and on and each difference read (D-186 section 2); the arena
guard over the matrix, paired by seed against the current bot, not clearly weaker or slower (D-186 section 4); the
identity set unchanged; the full `ctest` green.

### M156d: the bot reads a set building up, the end of the battle, and keeps holders (D-188)

From the user's third playtest (2026-12-22) and their asks the same night: plan ahead to spoil the opponent's mission,
and notice a set (every central objective) building up. The coordinator's thread, bot, arena and tests only.

**Scope.** Three `MoveWeights` keys read through `CardReading` (`normal/mission_values.hpp`), each changing nothing
outside a mission-pack game's cards: `set_build` (an objective not held is worth its share of a set, both sides),
`late_cards` (the end of the battle's scorings in the area sets and the card term) and `keep_holders` (a unit alone on an
objective worth VP stays out of the attack groups).

**Done when:** both of the user's exported games replayed with the keys at 0 and at their defaults and the differences
read (D-188 section 5); the arena guard over the matrix and random rosters, paired by seed, not clearly weaker or slower
(D-186's standard); the full `ctest` green.

### Ranks: the bot's units in two ranks over a long line (D-194)

From the user's ask of 2026-12-24 (ranks look better than a really long line; a nice-to-have, relayed by the
coordinator as a modest yes). The coordinator's thread, bot, arena and tests only.

**Scope.** One `MoveWeights` key, `ranks`: the move score's shape term (`- ranks x line_share` for a unit of five models
or more out of combat, `normal/formation_shape.hpp`) and two-rank candidates wherever a line abreast was offered (beside
a partner, on an objective area, in and behind terrain); the arena's summary counts units in a line at the end of their
turn.

**Done when:** the arena guard over the matrix, paired by seed against the current bot on each side, not clearly weaker
or slower (D-186's standard), and fewer units in a line (D-194 section 5); the older bot-game pins played with
`wh40k::test::without_d194`; the full `ctest` green.

### The fourth playtest: secondary cards and charges (D-293)

From the user's playtest of 2026-12-26 ("in general the bots just dont seem to be scoring much vp", "was a boring game",
"needs to be a balance of fun and not shit") and their yes the same evening to the coordinator's three fixes: play the
secondary cards properly, value objectives over the whole game, get melee units charging more. The coordinator's
thread, bot, arena and tests only.

**Scope.** First `kill_cards` (what the cards score for destroying an enemy unit, core's read-only `kill_values`, counts in
the shooting aim and the charges) and `charge_aggression` (the charge decisions weigh our own losses as the move score
does); discarding dead cards was tried and dropped. Then, by the user's measure of the same night (the VP the bot scores,
not its win rate) and D-294's failing scenarios, in the coordinator's order: the mission's actions (`mission_actions`),
the charges it passed up and the weakly held centre (`mission_aggression`, `mission_charge`), home under attack (read, not
changed) and moving units to score the secondary cards held.

**Done when:** the VP gained a turn on D-294's tuning scenarios is up by more than twice the error, the held-out ones agree,
and one run of full games over the matrix confirms it; `wh40k::test::without_d293` for older pins; the full `ctest` green.

### Late home defence for the bot (D-296)

The next of the user's bot fixes (D-293), from the failures D-294's scenarios found; the bot, its tests and one scenario.

**Scope.** Why the bot loses a home objective in the last rounds, and what it doesn't weigh there: `mission_fight` (a
mission-pack game's pile-ins and consolidations count the objectives). Two other fixes tried and dropped.

**Done when:** full games over the matrix show more VP for the bot, conceding no more; the held-out scenarios no worse;
`wh40k::test::without_d296` for older pins; the full `ctest` green.

### The matched pair: Chaos Space Marines and Tyranids at 1000 points (D-297)

The user's ask (2026-12-26, yes on 2026-12-28): a balanced pair, the default at 1000 points, the lists of before kept.

**Scope.** Two Incursion lists in `data/armies/`, `Faction::starting_army`, the game's builder starting on them. No rule or
bot change.

**Done when:** both lists are legal rosters; a modest set of bot games with mission cards on, from both sides and both turn
orders, finds nothing lopsided that a small change to the lists fixes; the lists of before load from the builder; the full
`ctest` green.

### M226: the Imperial Knights' texts with no new form (D-256)

Batch 4.6 (D-250, the coordinator's approval of 2026-12-26): the survey's 49 rows "M226" (the draft's 50 but Magos
Questoris, which the survey moved to M228), records only (no engine change), alongside M220-M225.

**Scope.** The records of the Valourstrike Lance, Questor Forgepact, Gate Warden Lance, Questoris Companions,
Spearhead-at-Arms, Freeblade Company, Dominus Foebreakers and Throne-bonded Outriders texts that today's forms express
(detachment rules, enhancements, stratagems) and the allied Adeptus Mechanicus datasheets' abilities, in
`data/rules/imperium_imperial_knights/` and `data/rules/imperium_adeptus_mechanicus/`; a row that turns out to need a new
form or another row's record is left for its milestone and said so.

**Done when:** each record tested as `AR_<Rule>` (`tests/m226_records_test.cpp`), `D256_Survey` green (every row applied
or not in play in the regenerated coverage report), the full `ctest` green.

**Results:** 49 records (D-256): 47 applied, Doctrina Imperatives and Baffling Data Screed not in play (22.02); Magos
Questoris left for M228 (it reads Sacristan Pledge's use, an M228 row).

---

### M201 (batch 4.5, D-231): Astra Militarum's tanks and infantry load

Scope by the batch's design (M200, section 3 and section 5's M201 row), in three pull requests: (1) PF1, the BSData
profile types the fetch tool skipped, for every faction, with profiles inside info groups, and a record or a stated
reason for each key it adds to a finished catalogue (done: D-231 sections 1-4); (2) the footprints of the hulls with a
source and the X5 links (done: D-231 section 5); (3) list building for the infantry datasheets, a sixth pass on M181d's
fifth (D-231 section 7).
Acceptance: `D231_*` and `AR_` tests, the batch surveys unchanged but for a key this brings in (row 261), full `ctest`,
the coverage reports regenerated.

### Batch 4.6: the Knights, Imperial and Chaos (M220 onwards)

Fifth in the user's faction order (2026-12-08: "the Knights (Imperial and Chaos)"), started before batches 4.4 and 4.5
end by the coordinator's ruling of 2026-12-25 (the user asked for as much at once as the usage allows). Batch mode, as
batch 4.3: each milestone starts from its handoff, a rule the text leaves open is decided conservatively and marked "own
decision" in its decision file (D-250 onwards: M220 D-250, M221 D-251, ..., M232 D-262), records written by hand, tests
(`AR_<Rule>_*` for records), the full `ctest` and both identity sets, and a PR merged into `main` after Codex's review.
Shared engine forms are built once across batches 4.4-4.6 (the handoff folder's `forms_*.md`).

1. **M220: the survey and the design of batch 4.6** (high, plan mode). ✅ Done: D-250; the design approved by the
   coordinator on 2026-12-26. Every text not applied in the two catalogues, the texts BSData keeps in infoGroups, the
   Acastus datasheets' and Sir Hekhtur's, classified by case and record milestone; the case vocabulary fixed.
   - Acceptance: `docs/dev/coverage/batch46_survey.{md,json}`, a row per text with its cases and record milestone,
     `D250_Survey` checking every rule not applied in the two catalogues has one; the vocabulary in D-250 section 2.
   - Results: 186 rows (167 inventory texts, 168 keys; 15 infoGroup texts, X9; 3 texts of the 4 Acastus datasheets
     that don't load, X7; Sir Hekhtur's, X8). 93 need no new case; texts needing each engine milestone's cases M222 14,
     M223 43, M224 31; records by milestone M225 40, M226 49, M227 34, M228 56, M229 4, M230 3.
2. **M221: data** (high): the four Acastus Knights' hull footprints (sourced, for the user's spot-check), Sir Hekhtur's
   datasheet from Wahapedia 000002770, the Chaos Magaera's faction keywords, bearer and tag corrections (D-250 section
   5), and the infoGroups if M201 doesn't read them (the coordinator's ruling 2). ✅ Done: D-251. The Acastus kit's
   210 x 115 mm oval (a forum lead, for the user's spot-check): all four load, and the texts they bring into the
   finished batches' catalogues have records (Damaged, Sunderer of Fortresses, Bastion of
   Firepower: M229's, brought forward); Sir Hekhtur's datasheet by the new correction kind `add_datasheet` (no
   catalogue offers him); the Magaera's faction keyword, Cruel Lashmaster's and Iconoclast Idol's bearers, Hunting
   Warpack's WAR DOGS tag, the Tech-Priest Manipulus' and Dominus' Feel No Pain dropped (Lords of the Forge's) and the
   Knight Defender's "Defender's Duty (Bondsman)" name; the infoGroups are M201's (PF1).
3. **M222: Oaths and Dread** (xhigh): KR1, KO1-KO3, KD1, KD2 on test-only records.
4. **M223: Bondsman, the defensive line and Malefic Surge** (xhigh): KB1, KL1, KS1 on test-only records.
5. **M224: conditions, auras, grants and stratagems** (xhigh): KA1, KH1, KG1, KM1, KT1-KT3, KC1, KW1 ([CONVERSION]),
   KX1, and any variant of a sibling's shared form a merged sibling left out.
6. **M225: Chaos Knights records with no new case** (high): 40 texts. ✅ Done: D-255; 40 records in
   `data/rules/chaos_chaos_knights/` (the eight detachments' rules, enhancements and stratagems no new case needs),
   each tested as `AR_<Rule>` with `D255_Survey`; no engine change.
7. **M226: Imperial Knights and allied records with no new case** (high): 49 texts.
8. **M227: Chaos Knights records on the new cases** (high): 34 texts (needs M222-M224 and the siblings' M188, M191,
   M203, M204).
9. **M228: Imperial Knights records on the new cases** (high): 56 texts (Magos Questoris from M226) (needs M222-M224, the infoGroups' keys, and
   the siblings' M189, M190, M191, M203, M204).
10. **M229: the Acastus' abilities and Code Chivalric's Deed and Quality keys** (medium): 4 texts, and the Deed and
    Quality profiles' keys if a fetch keys them (M201 doesn't, D-250 section 5). M221 wrote the 3 X7 texts' records
    (D-251 section 2), the Imperial Porphyrion's Bastion of Firepower among them (PF1 reads it).
11. **M230: the long tail** (xhigh): Sir Hekhtur, Tyrant's Shadow, Animalistic Rage.
12. **M231: the client and the bot for batch 4.6** (xhigh): D-176's pattern (the Oath and Dread pickers, Bondsman and
    the defensive line on the board, the bot's Oath, Dread, Bondsman and foundation choices).
13. **M232: the review** (high): D-177's pattern, batch 4.7 proposed.

**Done when** (batch 4.6): every datasheet of the two factions and the two Knights libraries loads and has list
building, Sir Hekhtur included (the allied datasheets of other catalogues are their batches', D-250 section 5);
every rule they offer is applied by a record or a hand-written rule and tested, the allied units' included; with army
rules on, a bot-against-bot game with each of the 16 detachments runs to the end clean and the soak stays clean; with
army rules off every game plays byte for byte as before; the coverage table shows nothing "not applied" in the two
catalogues but the rules not in play; the review has proposed batch 4.7.

---

### Test scenarios for the bot (D-294)
The user's request of 2026-12-26: set positions against a hard-coded opponent, to see how the bot reacts and to tune it
on VP. `wh40k_bot_scenarios` and `data/bot_scenarios/` (`docs/dev/bot_scenarios.md`).
- **Acceptance:** one command plays every scenario repeatably and prints VP gained and conceded, checks, and a script's
  VP on the same positions; it compares two bots' settings or two builds; it tunes on one set and checks on another that
  shares no position; no bot decision changes.

## Later (post-V1, rough order)
The long-range map from here to a full game with any army on any mission (phases, order, open questions) is
`docs/roadmap.md`. The items below are the nearer, smaller ones; each roadmap item still becomes a milestone here first.

- **Playtest feedback (2026-12-12):** `docs/playtest_feedback.md`, seven items from the user's play of `main` after
  batch 4.1: items 1, 2, 4, 5, 6 and 7 and item 3's cards are done (D-158 to D-162; item 6, the bot playing to survive,
  in M156); item 3's other descriptions wait for the user's worst examples.
- **Second playtest (2026-12-20):** `docs/playtest_feedback.md`'s "Second playtest", 21 items: the clarity batch (items
  1-15 and 17-21, client display only, D-181) and the bot's item 16 in M156b (D-182;
  which unit holds an area, a cheap one, is open: D-182 section 7); `hold_denial` and `shooter_charge` on in M156c by the
  user's standard of 2026-12-22 (D-186).

- **Code review (2026-12-22):** the whole-codebase review's eight bugs and its smaller points are fixed (D-183). Undo's
  speed, the bot's slow decisions and splitting the very long functions are separate work.

- **Idea, not planned (the user, 2026-12-28): a companion app for learning the rules.** A Cloudflare Pages site with short
  lessons and quizzes, like the user's toki pona app: the turn and the attack sequence first. Practice questions
  generated from VibeHammer's unit data; board puzzles ("can this unit charge?") later, if the rules engine can run in the
  browser (untested). Lessons in our own words, because Games Workshop owns the rules text. Open for the user: public or
  only for them, and a link to the toki pona app to match.

- **Idea, not planned (the user, 2026-12-28): a Windows installer with an optional auto-updater.** A normal setup file with
  a Start menu shortcut; saves, army lists and settings kept outside the install folder, so an update can't touch them.
  At the start the game checks for a newer version and offers "Update now" or "Later"; it can be turned off and never
  interrupts a battle. Windows will probably warn of an unknown publisher unless the installer is signed with a paid
  certificate. Open for the user: only for them or for friends too, which decides where updates are downloaded from.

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
     objectives, holds home, trades carefully), as weight presets on the one bot. *M156 (D-162): the Aggressive bias
     is the `aggression` key (0.5), on by default with `purpose`; a Tactical preset and a choice in the client are
     open.*
3. **Unit-specific abilities** for the two V1 units (Bolter Discipline, Tactical Mainstay, Skulking Horrors, Synapse).
   *Phase 4: Skulking Horrors and Synapse are batch 4.1's (M145–M155, the stock lists); Bolter Discipline and
   Tactical Mainstay come with Space Marines.*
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
