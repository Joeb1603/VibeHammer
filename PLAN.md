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

V1 (M0–M13) and the post-V1 milestones M14–M144 are done; Phase 1 of the roadmap ended with M117, Phase 2 with M134, Phase 3 with M144, and M145 begins Phase 4. Their full text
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
- **The bot declines optional uses and faction stratagems until M154.** Mandatory effects apply to its units as to
  anyone's.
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
  - three detachment rules, ten enhancements and 18 stratagems.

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

1. **M145: the effect layer's design, one modifier pipeline and the rules inventory** (max, plan mode). Its full
   section is below.
2. **M146: the record kernel and passive effects** (xhigh).
   - *Records* are read strictly and copied into the state only when a game turns army rules on, so a save or a replay
     is self-contained. A stale record is not applied.
   - *Where a record attaches:*
     - a faction ability, only when the army faction matches a faction keyword on the unit's datasheet (22.02, and
       D-146's "faction keywords in play");
     - a wargear ability, to its bearer until the bearer is destroyed (22.04);
     - "while leading" (19.04);
     - an enhancement, to its model;
     - a detachment rule, to the army.
   - *Passive blocks,* each with its conditions:
     - characteristic and roll modifiers, through M145's pipeline;
     - granted weapon abilities, core abilities and keywords;
     - cover and critical thresholds;
     - ignoring modifiers (02.02.02) and modifying damage (05.04.02);
     - auras (22.01: a model is within range of its own aura, and the same aura applies once per unit).
   - *Records:* the stock lists' passive rules, e.g. Onslaught, Synapse's +1 S, Guardian Organism, Stabilisation
     Talons, the Chaos Lord's marks, the Terminator Champion's gifts, Conduit of Chaos and Warmaster's Gift.
   - 22.01, 22.02 and 22.04 leave `D119_Coverage`'s exemptions.
3. **M147: re-rolls and roll changes** (xhigh).
   - Re-rolls:
     - of all the dice or only the 1s;
     - mandatory, or the roller's decision (as [TWIN-LINKED]'s is);
     - of one die, once per turn or phase;
     - never more than once (D-011, 01.05.02), and a roll of several dice added together is re-rolled whole.
   - Roll changes: a test on 3D6 (Synapse's battle-shock), and a die set to a value (01.05.08).
   - *Records:* the Legionaries' Veterans of the Long War, Synapse's battle-shock, and the Terminator Champion's Warp
     Stalker.
4. **M148: triggered effects** (xhigh).
   - Triggers: the start or end of a phase or turn, a unit selected to shoot or fight, a unit that has just shot, a
     model destroyed.
   - Optional uses and choices, each a decision of its player's, with declining listed first.
   - Durations as one lifetime mechanism (01.02.02's persisting effects), in place of per-rule flags.
   - Once-per limits (01.03.01), and rules that happen at the same time resolved in 01.03.02's order.
   - Leadership tests (01.06.01), mortal wounds (06.02), psychic attacks (22.03), healing and returning models
     (02.02.04, 01.02.03), and gaining CP.
   - *Records:* Dark Pacts, Shadow in the Warp, Focus of Hatred, Hyper-adaptations, Empyric Wellspring, Chance for
     Glory, Despoilers, Death Scream, Resilient Organism, Eye of Abaddon and Mark of Legend.
   - 22.03 leaves `D119_Coverage`'s exemptions.
5. **M149: faction stratagems as data** (xhigh).
   - A stratagem record holds its CP, WHEN as a window timing, TARGET as a unit filter, EFFECT built from the blocks,
     and its restrictions.
   - The closed `Stratagem` enum becomes an id; the ten core stratagems keep theirs. New window timings are added as
     the records need them.
   - 15.01's limits apply to every stratagem, and 15.01.01's cost changes are in (Lord of Chaos, Will of the Hive
     Mind).
   - *Records:* the 18 stratagems of the stock detachments, except those that wait for M150 or M151.
   - The client words their cards from their structure (D-135's way).
   - Format 8 is kept if every older file reads the same (army rules are opt-in). Otherwise a new format reads older
     files as before.
6. **M150: out of sequence, and eligibility** (xhigh).
   - Reactive and extra moves; shooting or charging after advancing or falling back; Fights First granted; redeploying
     before the battle.
   - *Records:* Skulking Horrors, Millennia of Experience, Overrun, Black Crusade, Eager for Vengeance, Alien Cunning
     and Bringers of Despair.
7. **M151: the long tail, and the stock lists complete** (high).
   - Each rule that no block fits gets a new block if other rules will use it. Otherwise it gets a small hand-written
     rule behind the record interface, with its own tests (e.g. Death Frenzy's fight on death, 05.04.05).
   - Every rule of the four stock lists is applied. With army rules on, a bot-against-bot game with each of the three
     detachments runs to the end.
   - A replay with army rules on.
8. **M152: muster rules** (high).
   - Typed muster rules (M144's `"muster_rules"`): Titanic Support (Wahapedia 000008534), Freeblades (000008461),
     Dreadblades (000008514) and the Titanicus Traitoris keyword swap.
   - The 101 unknown category limits are read from BSData's conditions, so `unverified_limits` notes only what is still
     unread.
   - The 116 bearers are corrected (the user's answer above), and BSData's other bearers are cross-checked in
     `docs/dev/coverage/roster_data.md`.
9. **M153: the client for army rules** (high).
   - Decisions in words: an optional use, a choice, a selection.
   - Each modifier with its source, on the dice cards and the attack previews.
   - Auras drawn on the board.
   - Stratagem cards worded from their structure.
   - `M153_*` logic tests and screenshots under `xvfb-run`, with the manual mouse checks listed for the user.
10. **M154: the bot for army rules** (xhigh).
    - The bot's own arithmetic moves onto core's queries: Twin-linked, Feel No Pain and the move allowances.
    - One chooser, which simulates each answer, answers optional uses and faction stratagems. Each new behaviour is
      behind a key that is on by default only if it measures better.
    - A second identity set, with army rules on, is recorded as its reference.
    - Decision times are measured at 2,000 points.
11. **M155: the review** (high).
    - The coverage table is regenerated, and the arena and the soak are run with army rules on, for every faction.
    - A review document goes in `docs/dev/reviews/`, like Phase 3's.
    - The sentence-form reader is measured (the user's answer above).
    - Batch 4.2 (the rest of Chaos Space Marines and Tyranids) is planned with the user.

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
- each decision file's "own decision" marks, and M145's design (plan mode);
- 22.05 Plunging Fire's TOWERING clause (D-119 part 3): it needs no z axis, and TOWERING datasheets (Knights, Titans)
  load since M136. Should it be one more source in M145's pipeline?
- carried from Phase 3 (`docs/plan_archive.md`, "Phase 3 of the roadmap: the batch"), still open:
  - the manual mouse checks of M140 and M141 on Windows;
  - a real New Recruit export checked against M141's import (D-143);
  - the spot-check of the researched hull footprints (M136) and of the Titans' (M144, D-146);
  - the corrections' sources (M144, D-146 section 1);
  - the Cybernetica Datasmith, Lemartes and the Primaris Psyker (each with an unreadable Feel No Pain), and the
    datasheets that don't load: each with its faction;
  - the 10 enhancements BSData ties to a datasheet or a selection (D-139, D-140): M152's cross-check;
  - Pactbound Zealots' "same Mark of Chaos" pairings (D-139): batch 4.2;
  - the Windows workflow's first full run since PR #73: M145 makes one.

---

## M145: the effect layer's design, one modifier pipeline and the rules inventory (D-147)

**Scope:** the roadmap's Phase 4, items 1–3.
- The effect layer's design, from a survey of real rules.
- One modifier pipeline for every characteristic and roll, with play unchanged.
- The rules inventory, with the coverage report and the pre-game notice.

The milestone runs in plan mode: the design below is the brief, and the approved plan settles the types and the
files.

In scope:
- The survey and the design (D-147): the blocks, the record format, where a record attaches, the order rules resolve
  in, decisions, the state a rule keeps, and what the bot's simulator sees.
- One modifier pipeline. Today's modifiers move onto it, the bot's odds and the client's previews read it, and every
  game plays exactly as before.
- One query for a weapon's abilities in an attack: its own, and any granted.
- The rules inventory in core, the generated coverage report (`docs/dev/coverage/army_rules.md` and `.json`) and its
  test.
- In the client: the pre-game notice and the datasheet window's labels.

Not here:
- Any record or army rule applied (M146 onwards).
- The muster rules (M152).
- UI beyond the notice and the labels (M153).
- Any bot change beyond reading the new queries (M154).

**Rules:**
- The app's rules on how rules combine (the batch's list above). Above all:
  - 02.02.01 Modifiers:
    - the order: set or replace, multiply, add, divide, subtract, round up;
    - the limits on M, T, Sv, InSv, Ld, OC, Range, A, WS, BS, S, AP and D;
    - what improving and worsening mean;
    - hit and wound rolls modified by ±1 at most, and charge rolls at most 12;
    - detection range and Lone Operative within 9"–30";
    - a stratagem's CP raised by at most 1, and never below 0.
  - 02.02.02 Ignore Modifiers.
- The rules whose modifiers move onto the pipeline:
  - 05.01–05.04 (the rolls);
  - 10.06 Close-Quarters Shooting, 10.07 Indirect Shooting, 15.09 Snap Shooting and 17.03 (shooting at engaged
    MONSTERS and VEHICLES);
  - 13.08 Benefit of Cover, with 24.33 Stealth and 15.10 Smokescreen;
  - 15.03 Epic Challenge's [PRECISION];
  - 24's modifying weapon abilities ([HEAVY], [LANCE], [MELTA X], [ANTI-X Y+]) and the app's 24.39 Damaged.
- 22.01–22.04: designed for here, applied from M146.
- Decisions:
  - D-006 (batches of attacks), D-011, D-024 (no rules logic in the client) and D-054 (the bot);
  - D-093 (the app's rules), D-125 and D-135 (structure, not prose);
  - D-142 (the coverage line), D-146 (corrections and stale entries), and D-147 (this one).

**Design** (plan mode settles it; D-147 records it)
1. **The survey.**
   - Every rule of the stock lists (above).
   - A sample from the next factions in the order: for Space Marines, Necrons, Astra Militarum and the Knights, the
     army rule, one detachment's rule, two enhancements and three stratagems each.
   - The engine's own rule-shaped features: Command Re-roll, [TWIN-LINKED], Stealth, Smokescreen, Epic Challenge and
     Counteroffensive's Fights First.

   D-147 has a table that breaks each rule into blocks, or marks it long tail with the reason.
2. **The blocks.** The survey fixes the list; it is not guessed. The blocks say:
   - when a rule applies: always, while leading or led, in a phase, as an aura, on a trigger;
   - to whom: this model, its unit, the bearer, units with given keywords within a range, the target, the attacker;
   - what it does (the roadmap's list);
   - for how long (01.02.02);
   - how often (01.03.01);
   - whose decision it is;
   - in which order rules resolve (01.03.02).
3. **The record format.**
   - A JSON record per rule, in `data/rules/<catalogue>/`.
   - Its key and text hash, as in the batch's own decisions above.
   - Read strictly, like the scoring language (D-123).
   - How it attaches at build time: 22.02, 22.04, 19.04, an enhancement's model, the army's detachments and their
     stratagems.
   - Copied into the state only when a game turns army rules on.

   M145 writes no records: it fixes the format that M146 reads.
4. **The modifier pipeline.**
   - One query per characteristic and per roll, returning the value with each modifier and its source:
     - a model's M, T, Sv, InSv, W, Ld and OC;
     - in an attack, the weapon's A, BS or WS, S, AP, D and Range;
     - the hit, wound, save, damage, advance, charge and battle-shock rolls, and any others the survey finds.
   - 02.02.01's order and limits, and D-011's caps, in one place.
   - Today's sources move onto it:
     - cover (13.08, 24.33 Stealth, 15.10 Smokescreen, 10.07);
     - [HEAVY], [LANCE], [MELTA X], and [ANTI-X Y+]'s critical wounds;
     - 10.06, 17.03, 10.07's hit penalty and 15.09;
     - the app's 24.39 Damaged, and 15.03's [PRECISION].
   - The attack's context is carried in: attacker, target, weapon, phase, charged, stationary, distance. So
     `batch_context` no longer re-derives [HEAVY] and the charge from the totals. Attacks are still grouped into batches
     as D-006 groups them.
   - A weapon's abilities in an attack are one query, its own and any granted. The attack sequence reads it wherever it
     reads a raw `has<T>()` today.
   - The saved fields stay as they are (`WeaponSelection`'s `hit_modifier_rules` and the rest), so every save and
     replay reads and writes byte for byte.
   - The bot's odds and the client's previews read the same queries. The odds are `ai/analysis/odds.cpp`, with its own
     cover, 10.06 and 17.03 and its cache key.
5. **The rules inventory.**
   - A core query lists each side's rules: army rules, detachment rules, enhancements, datasheet and wargear abilities,
     and the stratagems of its detachments.
   - Each rule has its source and its status: applied by the engine (a core ability), applied by a record, or not
     applied and why.
   - Stratagems reach core through records, or through generated stubs (name, CP, detachment, Wahapedia id and text
     hash; never the text). Plan mode decides which.
6. **The coverage report:** `docs/dev/coverage/army_rules.md` and `.json`. It is the phase's progress bar (the
   roadmap's item 3).
   - It is generated by the fetch tool, with the checker's verdict (`wh40k_datasheet_check`, D-137).
   - Per faction and kind, it counts the rules, those with records, those hand-written, those not applied, and the
     stale ones.
   - A test checks it against the engine, as `D137_Datasheets` checks the datasheets' report.
7. **The client.**
   - The pre-game notice. Before a battle starts, both players see each side's rules that are not applied, by unit and
     for the army. With army rules off, one line says so.
   - The datasheet window's labels per ability (applied, or not applied and why), in place of "shown only: not applied
     yet".

**Acceptance**
- [ ] D-147: the survey table, the blocks, the record format, attachment, sequencing, decisions, state and the bot's
  view, with each app rule cited through D-093. The batch's own decisions are listed for review.
- [ ] The pipeline: every characteristic and roll read in play goes through it.
  - Tests on test-only sources for 02.02.01's order and each limit (`R02_02_01_*`), for 02.02.02, and for D-011's caps.
  - A granted ability is seen through the abilities query.
- [ ] Play unchanged:
  - every replay and save byte for byte (`TheSavedFileMatchesTheGame`);
  - the identity set and the matrix identical with `--per-game`;
  - the soak clean.
- [ ] The inventory: tests on the stock lists (every rule listed; none applied but the core abilities). The report is
  generated and checked by its test.
- [ ] The notice and the labels: `M145_*` logic tests and a screenshot under `xvfb-run`; the mouse check is listed for
  the user.
- [ ] `D119_Coverage` passes, the full `ctest` passes, and the Windows workflow is run. The refactor spans core, the
  bot and the client, and this is the first full Windows run since PR #73.
- [ ] Docs:
  - `CLAUDE.md`: the summary, the pipeline under Architecture, and the layout's `data/rules/` and report;
  - `docs/dev/bot_arena.md`, if the bot's odds change shape;
  - the roadmap's Phase 4 items 1–3, marked started.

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
