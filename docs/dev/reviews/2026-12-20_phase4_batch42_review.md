# Batch 4.2 review: what was delivered, what was checked, the reader re-measured, the bot's slowest decisions, and a proposed batch 4.3 (2026-12-20)

M170 (D-177) ends batch 4.2 (M157–M170) of the roadmap's Phase 4, army rules as data (`PLAN.md`, "Batch 4.2: the rest
of Chaos Space Marines and Tyranids"). It changes no engine, client or bot code. It regenerates the coverage table,
plays a bot-against-bot game with every detachment of the two factions with army rules on, runs the soak with army
rules on for every faction, re-measures the sentence-form reader against batch 4.2's blocks, looks at the bot's
decision times at Strike Force, gathers what is open for the user, and **proposes** batch 4.3 (Space Marines with the
chapters, the next faction in the user's order). By the project's standing rule the coordinator answers section 8's
questions, and batch 4.3 is planned in `PLAN.md` from the answers.

## 1. What batch 4.2 delivered, milestone by milestone

| Milestone | Decision | Delivered |
|---|---|---|
| M157 | D-163 | The survey (549 texts, 594 source keys, each with its block cases and record milestone: `docs/dev/coverage/batch42_survey.{md,json}`), the case vocabulary of M158-M161, the rules that are no record (D-163 section 4), the keyword corrections (two new correction kinds, 12 corrections) and the arena's matrix with the stock rosters. |
| M158 | D-164 | Conditions, subjects and durations: the unit's state as filter parts (strength, battle-shock, this turn's moves, objective range, zones, edges, near, in an aura, ...), the attack's own conditions, `"while"`, `"if"` / `"unless"`, `"who": "selected"`, test modifiers, five lifetimes, one record for several datasheets. |
| M159 | D-165 | Triggers and their steps: has fought, destroys a unit or model, a model destroyed, set up, declares a charge, ends a charge move, selected to move, the Reinforcements step, a test taken, targeted; pools, rolls and tests per unit, heals, a table's rows, 08.03 widened by an aura, the fight-on-death variants. |
| M160 | D-166 | Reserves, set-up and moves: into Strategic Reserves by a rule (20.02), set-up permissions and denials, Advance and Charge changes, moving through models and terrain, a rule's surge move, pile-in and consolidation, Desperate Escape forced, D3+3" moves. |
| M161 | D-167 | Grants, stratagems and objectives: core abilities granted (Lone Operative, Infiltrators, Scouts, Deep Strike; conditional Stealth and Fights First), six more weapon abilities, Sv and InSv by attack type, cover denied, ineligibility, halved D and OC, AP on a Critical Wound, riders on another rule, Fire Overwatch changed, 15.01.01's free, regardless and opponent's +N CP, securing (14.03). |
| M162 | D-168 | The Marks of Chaos (list building, keywords, the importer, random rosters) and six Chaos Space Marines detachments with Pactbound Zealots: 66 records. |
| M163 | D-169 | Eight more Chaos Space Marines detachments: 76 records. |
| M164 | D-170 | The Chaos Space Marines' datasheet abilities: 85 records; four hull footprints sourced; list building for five more datasheets. |
| M165 | D-171 | The Tyranids' nine detachments: 65 records. |
| M166 | D-172 | The Tyranids' datasheet abilities and shared rules: 62 records; [HARPOONED]; three hull footprints; a fetch-tool pass giving 61 datasheets list building. |
| M167 | D-173 | The allied units' rules in the Chaos Space Marines catalogue (Chaos Daemons, Chaos Knights, Titans, Unaligned Forces): 139 records, the status "not in play" for 15 rules that act only in another faction's army. |
| M168 | D-174 | The long tail, part 1: 43 records (Feel No Pain through the state, [BLAST]'s count, retaliation, Deadly Demise triggers, a detachment's muster parts, ...). |
| M168b | D-175 | The long tail, part 2: the 32 heavy texts (new units added to the army, markers, a detonation, models added, models set back up, a datasheet switched, a Leader attached in play, a rule's shooting and charge out of phase, ...). |
| M169 | D-176 | The client and the bot: every record worded without raw JSON, the two slips of the user's answer 9 fixed, the bot's answers to the new positional decisions (`rule_positions`), the chooser's turn horizon (`chooser_turn`), `stratagem_discounts` on. |
| M170 | D-177 | This review. |

In all, 612 record files ship (`data/rules/chaos_chaos_space_marines/` 429, `data/rules/tyranids/` 183; 44 after batch
4.1), with 114 test-only records, each shipped record tested as `AR_<Rule>` and worded by the client (`M169_Cards`).

Batch 4.2's "Done when", item by item:
- **Every datasheet loads (Crucible excepted) and every rule the two catalogues offer is applied and tested, the allied
  units' included:** the rules, yes (section 3: nothing "not applied" but the Crucible's two). The datasheets, all but
  one of the two factions' own: the **Khorne Lord of Skulls** still doesn't load (no sourced width for its hull, M164).
  Of the allied datasheets the Chaos Space Marines catalogue offers, seven don't load (the Chaos Acastus Knights
  Asterius and Porphyrion, the Feculent Gnarlmaw and the Skull Altar: hulls; the Unaligned Forces' Sentry Gun and
  Breaching Robot: hulls; the Searchlight: no T); answer 3 covered the two factions' own hulls only. Section 6.4.
- **With army rules on, a bot-against-bot game with each detachment runs to the end clean:** yes, all 27 (section 2).
  `PLAN.md` says 26; the catalogues offer 27 (Chaos Space Marines 17, Tyranids 10; batch 4.1's review left one of the
  two done out of its count).
- **The soak with army rules on stays clean for every faction:** yes: 108 of 108 rows clean, every game on the house mission and the pack clean (section 2).
- **With army rules off every game plays byte for byte as before; the army-rules identity set re-recorded where play
  changes by design:** yes, by each milestone (M158-M168b: the thirteen runs and the matrix identical line for line,
  and the seven army-rules runs identical with the `state` hash; M169 re-recorded the seven at its defaults,
  `docs/dev/bot_arena.md`). This review changes no code, so the M169 binary's results stand.
- **The coverage table shows nothing "not applied" but the Crucible and the rules not in play:** yes (section 3).
- **The review has proposed batch 4.3:** section 7.

## 2. What was checked

M170's own checks, on the Release `wh40k_bot_arena` and `wh40k_datasheet_check` built from `main` at e1d2347 (M169's
merge), Linux, GCC 13 `-O3`. One build note: GCC 13 at `-O3` reports M168b's `std::optional<int> limit` in
`scenario_loader.cpp` as maybe uninitialised, a false positive that `-Werror` turns into a failed Release build; the
review built with `-Wno-error=maybe-uninitialized` (that one warning, no other) and leaves the fix to batch 4.3's first
milestone (D-177 section 1).

- **The coverage table regenerated** (`python3 tools/fetch_bsdata.py --all --checker
  build/release/src/tools/wh40k_datasheet_check`): nothing changed, in `data/` or in the reports (1,086 datasheets
  converted, 991 load, 600 with list building; 10,518 rules: 733 by the engine, 1,684 by records, 52 hand-written,
  7,992 not applied, 57 not in play), as expected: no milestone since M169 changed a record or the fetch tool.
- **Not applied in the two catalogues:** in Chaos Space Marines none (20 army rules: 5 by records, 2 hand-written, 13
  not in play; 266 datasheet abilities: 260 by records, 4 hand-written, 2 not in play; 2 wargear abilities; 19
  detachment rules; 62 enhancements; 93 stratagems; 21 core abilities by the engine). In Tyranids two: the Crucible
  army rule and the Node Organism [Crucible]'s Alpha Warrior, both Crucible content (D-163 section 4 and the user's
  answer 5). The 15 not in play are D-163 section 4's nine and the six Chaos Daemons rules BSData links as shared rules
  (D-173), each "needs the army faction Legiones Daemonica" but Harbingers of Dread (Chaos Knights). One gap against
  D-163: the Crucible's reason in the report is the generic "D-147: no record yet", where D-163 section 4 promised a
  status that says why; batch 4.3's first milestone words it (D-177 decision 3).
- **Every detachment, bot against bot, with army rules on** (D-177 section 1: random Chaos Space Marines against
  Tyranids rosters at Strike Force, drawn as the arena draws them, `--army-rules 1`, the default bots):
  - *One game per detachment, on the house mission* (27 seeds, each detachment's first seed not taken: 1-19, 21, 23,
    24, 25, 29, 32, 52 and 67): **27 of 27 finished clean** (0 rejected, 0 reverted, 0 fallbacks), A 13 B 14, 19 to
    round 5 and 8 ended early by a wipe-out (rounds 3-4); 183-1,753 steps a game.
  - *The 14 seeds that cover all 27 between them* (1, 4, 5, 6, 8, 11, 13, 16, 23, 25, 26, 28, 29, 67), on the house
    mission and on the mission pack with the rosters' dispositions: **14 of 14 clean on each** (house A 7 B 7, pack A 4
    B 10; 0 rejected, reverted or fallbacks). With the 27 above (43 distinct games), every detachment played in 2 to 19 clean games.
  - *The rules the bots took* (the trace's decisions in the 27 per-detachment games and the 14 pack games): 514 UseRule, 585 UseStratagem (the core
    stratagems' too), 311 ChooseRuleOption, 188 SelectRuleTargets, 33 ReturnModel and 7 Redeploy answers. A decision
    of the detachment's own (its rule's option, its stratagems, its enhancements) was taken in 19 of the 27 detachments
    (Renegade Warband the most: Twisted Doctrine 29 times, Vendetta 9, four stratagems; Invasion Fleet's Rapid
    Regeneration 14 and Endless Swarm 8; Infernal Vigour 18). The other eight (Ambush Predators, Deceptors, Devotees of
    Destruction, Murdertalon Raiders, Nightmare Hunt, Renegade Raiders, Soulforged Warpack, Subterranean Assault) have
    passive or mandatory detachment rules (Masters of Misdirection, Raiders and Reavers, Rain of Ruin, Terror Made
    Manifest, ...: applied with no decision to log) and their stratagems weren't taken in those games; Debt to the
    Soulforge and Prey on the Weak are optional and weren't used. Random rosters under restrictive detachments are
    small: seed 11's Dread Talons and Murdertalon Raiders army at 2,000 points was two Obliterators and a Dark Commune
    (legal: `army_problems` is empty; the detachments' unit limits leave little to draw), a 183-step game.
- **The soak with army rules on** (`--soak 1 --games 3 --army-rules 1`, Strike Force): 108 faction rows (36 factions, 3 rosters each), 108 drawn, 108 clean; house mission 108 of 108 games clean, mission pack 108 of 108; 0 rosters with legality unverified; 4 datasheet rows left out for Phase 4 (unreadable Feel No Pain instances, D-144).
- **The decision times:** section 4.

## 3. The coverage numbers

`docs/dev/coverage/army_rules.md` counts every rule each of the 36 faction catalogues offers beyond the core rules (a
shared rule once in every catalogue that offers it).

| | Rules | By the engine | By records | Hand-written | Not in play | Not applied |
|---|---:|---:|---:|---:|---:|---:|
| Before batch 4.1 (M145) | 10,476 | 727 | 0 | 0 | | 9,749 |
| After batch 4.1 (M151-M155) | 10,476 | 731 | 51 | 3 | | 9,691 |
| After batch 4.2 (M169, regenerated by M170) | 10,518 | 733 | 1,684 | 52 | 57 | 7,992 |

The 42 more rules are the datasheets batch 4.2 made load (seven hull footprints, the Pink and Blue Horrors' model
types) and the Titans' keyword corrections; the 2 more "by the engine" are two more catalogues' bare "Sustained Hits"
detachment entry (D-153 decision 6). The records count in every catalogue that offers their rules: the Chaos Space
Marines catalogue's allied units' rules apply in the Chaos Daemons, Chaos Knights, Titanicus and the four legions'
catalogues too, which is why 612 record files apply 1,684 entries.

The two factions, applied / rules (catalogue entries; "not in play" counted as applied by D-163 section 4):

| Catalogue | Army rules | Datasheet abilities | Wargear abilities | Detachment rules | Enhancements | Stratagems | Core abilities |
|---|---|---|---|---|---|---|---|
| Chaos Space Marines, after batch 4.1 | 2 / 19 | 4 / 256 | 0 / 2 | 2 / 19 | 6 / 62 | 9 / 93 | 21 / 21 |
| Chaos Space Marines, after batch 4.2 | 20 / 20 | 266 / 266 | 2 / 2 | 19 / 19 | 62 / 62 | 93 / 93 | 21 / 21 |
| Tyranids, after batch 4.1 | 3 / 11 | 7 / 76 | 0 / 1 | 4 / 17 | 4 / 34 | 6 / 51 | 11 / 11 |
| Tyranids, after batch 4.2 | 10 / 11 | 82 / 83 | 1 / 1 | 17 / 17 | 34 / 34 | 51 / 51 | 13 / 13 |

The Tyranids' one army rule and one datasheet ability not applied are the Crucible's (section 2).

## 4. The bot's decision times at Strike Force, and the slowest decisions

D-176 section 6 measured the M169 defaults at Strike Force on the stock lists (p95 0.7 s, max 9.5 s) and on random
rosters at Incursion (max 16.6 s). The per-detachment games of section 2 are random Chaos Space Marines and Tyranids
rosters at Strike Force with every detachment's rules, so they are the widest look so far (D-177 section 1: three or
four processes on four cores, as D-176 measured).

**Per game** (the 27 house games): a game's p95 from 16 ms to 3.2 s (median 0.33 s; four games above 1 s), its
slowest decision from 21 ms to 30 s (median 1.6 s; five games above 5 s), the two bots' thinking from 0.5 s to 11 min
(median 43 s). The pack's 14 games are alike; the slowest decision of all, 42.6 s, is on the pack. The long games are
the large armies: seed 5 (Warpstrike Champions and Murdertalon Raiders, a 16-model Cultist Mob and 15 units, against an
Invasion Fleet of 17 units, three hordes of 11-19 Termagants, Hormagaunts and Neurogaunts) thought 11 min on the house
mission and 9 min on the pack; seeds 7, 12 and 17 about 4 min each.

**Where the time goes** (the 27 per-detachment games and the 14 pack games, 3,890 s of thinking, by the action the bot answered):

| Decision | Answers | Thinking | Share | Slowest |
|---|---:|---:|---:|---:|
| DeclineStratagems (a window declined) | 5,515 | 1,447 s | 37.2% | 41.6 s |
| UseRule (a rule's optional use in a window) | 514 | 404 s | 10.4% | 42.6 s |
| UseStratagem | 585 | 223 s | 5.7% | 12.5 s |
| **Reaction windows (the chooser)** | | **2,074 s** | **53.3%** | |
| StartMove | 2,710 | 1,123 s | 28.9% | 12.7 s |
| ProposeModelMove | 9,111 | 191 s | 4.9% | 4.7 s |
| DeclareCharge, StartChargeMove, DeployUnit | 859 | 202 s | 5.2% | 7.4 s |
| **Moving (the move planner)** | | **1,516 s** | **39.0%** | |
| Shoot | 1,168 | 244 s | 6.3% | 3.6 s |

**The slowest decisions are the chooser's.** Of the 24 slowest decisions in the house games, 21 are window answers
(declining every stratagem, "No Smokescreen", Rapid Regeneration, Shadow in the Warp, a Dark Pact) and 3 the move
planner's (a Predator's move, a Neurogaunts Advance, a charge move: 5-12 s, as before batch 4.2). The window answers'
cost is the chooser's turn horizon (D-176 section 5): each legal answer (every stratagem a window offers, on every
eligible unit, with and without a 15.01.01 cost change) is played out 8 times to the next turn's Movement phase, every
unit shooting in the playouts (`playout_shot`). The cost grows with the options and with the units the playouts move
and shoot, so it is worst at the start of the battle (most units alive, most stratagems affordable) with large armies:
all of the 30-43 s decisions are in battle round 1 of seed 5. A declined window costs as much as a used one: the
chooser plays out every option before finding none better.

Against D-176's numbers: the stock lists' p95 0.7 s and max 9.5 s are within these games' range; random rosters with
large armies reach four times the stock lists' slowest. M44's 500 ms p95 budget is met by 20 of the 27 house games. By
the coordinator's ruling 6, batch 4.3's client-and-bot milestone (M182) bounds the chooser's playouts by a budget,
measured so the bot uses no fewer rules (the user's priority, D-162).

## 5. The sentence-form reader, re-measured

D-157's verdict (no drafting tool) and its bar: "re-run it on Space Marines and Necrons; if more than about half would
be drafted whole, a drafting tool would be worth a milestone." The forms are frozen as M155 wrote them; only the
blocks they need are brought up to date (`--as-of m169`: a form whose "needs" batch 4.2 built counts as "has", each
checked against the record format's parser; D-177 section 2), and only the rules still not applied are read
(`--not-applied`).

| Set (distinct texts not applied) | Distinct | Whole, M151's blocks | Whole, M169's blocks | Read, a block missing (M169) | In part | Not at all |
|---|---:|---:|---:|---:|---:|---:|
| Every faction | 3,281 | 459 (14.0%) | 576 (17.6%) | 4 | 2,438 | 263 |
| Space Marines, the 12 catalogues (allied units' rules included) | 584 | 73 (12.5%) | 96 (16.4%) | 0 | 428 | 60 |
| Necrons | 201 | 32 (15.9%) | 43 (21.4%) | 0 | 148 | 10 |
| Chaos Space Marines and Tyranids | 2 | | 1 | 0 | 0 | 1 |

- **Batch 4.2's blocks moved about one rule in thirty** from "a block missing" to "whole" (117 of 3,281); almost every
  "needs" the forms name is built (four texts read whole but a block missing; still missing: a psychic, save, hazard
  or Feel No Pain roll's modifier, a weapon's Range modifier, a few grants: [CLEAVE], [RAPID FIRE], [TORRENT],
  [MELTA], Deadly Demise).
- **What limits the reader is its forms, not the blocks:** three texts in four are read only in part. In Space Marines
  the unread clauses are mostly named mechanics the forms don't know (Combat Doctrines in 47 texts, psychic levels,
  Templar Vows, chapter restrictions, tokens), the same finding as batch 4.1's (named mechanics, options, long texts).
- **The hand check:** 12 Space Marines rules the reader drafts whole, drawn at random: 10 would be the record a person
  writes, 2 wrong (Measured Strategist "selects a combat doctrine", a mechanic no block has; a Transport ability is
  capacity data, M111's transport block, not a step). Five in six, as batch 4.1's four in five.
- **The verdict stands: no drafting tool.** Space Marines 16% drafted whole, about 14% right; Necrons 21%: far below
  "about half". The reader stays a triage tool (its re-measuring mode is kept in the script); batch 4.3's survey
  milestone uses it to sort the Space Marines' rules, and batch 4.3's review re-runs it.

## 6. The open items for the user, in one place

### 6.1 Own decisions worth the user's look

Batch 4.2's "Open for the user" (`PLAN.md`) names D-163's own decisions (sections 3, 5 and 6), above all:
- **Afflicted** (the Plague Marines' Infused with the Blessings of Nurgle) as -1 T only in a Chaos Space Marines army
  (Death Guard's Plague is not chosen);
- **the Titanicus Traitoris keyword swap** (D-154) applied to the keywords a record's filters name (Titanic Fire
  Support's IMPERIUM reads CHAOS for a Chaos army's Titan);
- **the Traitor Enforcer's keywords** corrected through the table (CHAOS, INFANTRY, GRENADES) rather than by reading its
  model entries' categories, its HERETIC ASTARTES faction keyword left unread;
- **one record for a text on several datasheets** (`"datasheets"`);
- **the detachments' split between M162 and M163**, and the "already played" rules marked applied by what plays them
  (Leader's and Deep Strike's definitions, Sustained Hits', Hunter Organism; D-163 section 4.3).

Each record milestone's own decisions are in its decision file's "texts' open choices" section (D-168 section 5,
D-169 section 3, D-170 section 3, D-171 section 3, D-172 section 3, D-173 section 4, D-174 section 5, D-175 section 3)
and the engine milestones' in D-164 section 8, D-165 sections 4-5, D-166 and D-167; D-176's are its sections 4-6. The
ones that change play most, or that Space Marines will meet:
- **D-164 / D-165:** what each new condition and trigger reads (a unit "below Half-strength" by app 01.02.04's count;
  `ends_move` only for the Movement phase's moves; a trigger fires only with a record in play that has it).
- **D-166:** a rule's removal into reserves only between units' activations; a hazard modifier counted once however
  many engaged units hold it.
- **D-167:** a stratagem's cost capped at its own CP + 1 after every increase; "regardless" only for the reactions.
- **D-168 / D-169:** "D3" in a roll table read as a D6's faces in pairs; the phase of a stratagem naming two phases;
  a rule's move that can't stand not made.
- **D-170 / D-171:** Synaptic Imperatives and the Warmaster's options once each; Afflicted as -1 T; fight-phase
  stratagems at selected_to_fight.
- **D-174 / D-175:** Feel No Pain granted as an attack is allocated; a placed unit's templates built with the game; a
  model set back up placed by the engine.
- **D-176:** a key that makes the bot play more of its army's rules is on unless it measures clearly worse
  (`chooser_turn`, `stratagem_discounts`, `rule_positions` on; `rule_choices` off at +2 in 400).

### 6.2 The hull footprints awaiting the user's spot-check

Every kit in `tools/hull_footprints.json` is marked `"spot_check": true`; twelve are sourced, none checked yet:

| Kit | Footprint (mm) | Source | Since |
|---|---|---|---|
| Rhino (the plastic Rhino hull) | 115 x 75 | a scale article ("about 11 cm") | M136 |
| Warhound Titan | 216 x 178 | Warhammer Warband (8.5 x 7 in) | M144 |
| Reaver Titan | 305 x 254 | Warhammer Warband (12 x 10 in) | M144 |
| Warbringer Nemesis Titan | 343 x 279 | Warhammer Warband (13.5 x 11 in) | M144 |
| Warlord Titan | 406 x 356 | Warhammer Warband (16 x 14 in) | M144 |
| Chaos Land Raider | 165 x 152 | 40K Online forum (6.5 x 4 in hull, sponsons) | M164 |
| Chaos Predator (Annihilator, Destructor) | 116 x 97 | Bolter & Chainsword forum (a 1:1 3D model) | M164 |
| Chaos Vindicator | 115 x 75 | the Rhino's (own decision) | M164 |
| Noctilith Crown | 190 x 190 | DakkaDakka forum (the ring's outer size) | M164 |
| Harridan | 120 x 92 | Wahapedia's 10th edition base | M166 |
| Hierophant | 170 x 109 | The Magnet Baron's guide | M166 |
| Sporocyst | 100 x 100 | Wahapedia's 9th edition base | M166 |

Still without a source: the **Khorne Lord of Skulls** (a retailer's "just over 7 in" long, no width; the one own
datasheet of the two factions that doesn't load) and, among the allies, the Chaos Acastus Knights, the Feculent
Gnarlmaw, the Skull Altar, the Sentry Gun and the Breaching Robot. A measurement by the user would load each.

### 6.3 The manual mouse checks on Windows (batch 4.2)

A Strike Force custom battle with army rules on, Chaos Space Marines against Tyranids:
- [ ] M162: the builder's Mark picker on a Pactbound Zealots list (a unit's mark, the "same Mark of Chaos" pairings,
  the marks cleared when the detachment goes), a marked unit's keyword on its datasheet window.
- [ ] M163-M167: a detachment's stratagem buttons and cards (a Desperate Pact's Leadership test card, a TARGET of up to
  two units, a stratagem in Strategic Reserves), an aura ring of a new aura (Synaptic Nexus' Synaptic Control).
- [ ] M168: the builder's "Selected by" checkboxes of a detachment rule's muster selection.
- [ ] M168b / M169: a rule's set-up by hand (Seed Spore Mines' Spore Mines, a Tunnel marker), a marker placed by hand,
  a rule's shooting with only its target and a Decline button (Guns Blazing), a rule's surge move, Siege Shield's close
  quarters.
- [ ] M169: a window offering only a rule declines with "Decline", one offering both with "Use none"; a loaded save's
  melee pre-roll card says "fighting", army rules off too.
- [ ] Carried from batch 4.1 (its review's section 6.2) and Phase 3 (M140, M141).

### 6.4 Data issues

- **Datasheets that don't load:** the Khorne Lord of Skulls (its hull); the allies of 6.2; the Unaligned Forces'
  Searchlight (no T in BSData).
- **Datasheets that load without list building** (so the builder and random rosters can't take them): ten of the
  Chaos Space Marines' own (Chaos Lord in Terminator Armour, Sorcerer in Terminator Armour, Raptors, Traitor Guardsmen
  Squad, Khorne Berzerkers, Rubric Marines, Plague Marines, Chaos Lord with Jump Pack, Nemesis Claw, Red Corsairs
  Raiders: BSData forms the fetch tool doesn't read, each with its reason in `datasheets.md`; M164 left them for M168,
  and no milestone took them), the three Crucible champions, 27 allied datasheets, and the Tyranids' four spawned units
  with no points of their own (Spore Mines, Mucolid Spores, Ripper Swarms: placed by rules) and the Node Organism
  [Crucible]. Batch 4.3's datasheet milestone can take the ten with the Space Marines' (section 7.3).
- **The Sporocyst bio-weapon** has [HIVE DEFENCES], which the engine doesn't know: the weapon is refused (D-071).
- Carried from batch 4.1 and Phase 3 (`PLAN.md`, "Open for the user"): a real New Recruit export checked against M141;
  the corrections' sources (D-146 section 1); the Cybernetica Datasmith, Lemartes and the Primaris Psyker (unreadable
  Feel No Pain); the 10 enhancements BSData ties to a datasheet or a selection; the bearers' 69 differences.

## 7. A proposed batch 4.3: Space Marines with the chapters (a proposal)

**This is a proposal.** The coordinator answers section 8 first (the project's standing rule); batch 4.3 is then
planned in `PLAN.md`.

### 7.1 What is left

The twelve Space Marines catalogues (Space Marines and the eleven chapters: Black Templars, Blood Angels, Dark Angels,
Deathwatch, Imperial Fists, Iron Hands, Raven Guard, Salamanders, Space Wolves, Ultramarines, White Scars) share most of
their datasheets, detachments and rules (a rule is one source key however many catalogues offer it, and one record
applies it in all). Distinct texts not applied (the reader's corpus, D-177 section 2):

| Where | Texts | Army rules | Datasheet and wargear abilities | Detachment rules | Enhancements | Stratagems |
|---|---:|---:|---:|---:|---:|---:|
| Shared by every Space Marines catalogue | 197 | 19 | 87 | 16 | 29 | 46 |
| Space Wolves | 56 | 2 | 31 | 3 | 8 | 12 |
| Dark Angels | 50 | 0 | 28 | 3 | 8 | 11 |
| Black Templars | 45 | 1 | 21 | 3 | 8 | 12 |
| Blood Angels | 41 | 2 | 16 | 3 | 8 | 12 |
| Ultramarines | 22 | 1 | 14 | 1 | 4 | 2 |
| Iron Hands, Raven Guard, Salamanders, White Scars, Imperial Fists | 74 | 0 | 20 | 5 | 20 | 29 |
| Deathwatch, and texts two chapters share | 10 | 0 | 4 | 1 | 2 | 3 |
| **Space Marines' own** | **about 490** | | | | | |
| Allied units the catalogues offer: Agents of the Imperium (32 datasheets) | 56 | 3 | 52 | | | |
| Allied units: the Imperial Knights library (22 datasheets: Armigers, Questoris, ...) | 35 | 3 | 31 | | | |

The Titans' and Unaligned Forces' rules the catalogues also offer are applied already (M167's records apply wherever
their datasheets are offered).

**Detachments: 35.** Sixteen are in every catalogue (Gladius Task Force at 3 DP; Ironstorm Spearhead, Stormlance Task
Force, the Assault, Tactical and Devastator Brethren, Terminator Storm Force, Tacticus Attack and Firestorm Forces,
Phobos Shadow and Shock Forces, Gravis Linebreaker and Siege Forces, Ironclad Champions, Gauntlet Task Force and
Deathwatch Support at 1 DP each: a rule, 3 stratagems and 2 enhancements, Deathwatch Support 4 and 1). Nineteen are a chapter's own: Black Templars
3 (Marshal's Household, Fist of the God-Emperor, Vow-Sworn Crusaders), Blood Angels 3 (Angelic Inheritors, Encarmine
Speartip, Wrath of the Doomed), Dark Angels 3 (Inner Circle Task Force, Wrath of the Rock, Darkflight Pursuit), Space
Wolves 3 (Champions of Fenris, Saga of the Beastslayer, Saga of the Great Wolf), and one each for Deathwatch (Black
Spear Task Force), Imperial Fists (Ceramite Sentinels), Iron Hands (Medusa's Wrath), Raven Guard (Shadowmark Talon),
Salamanders (Forgefather's Seekers), Ultramarines (Blade of Ultramar) and White Scars (Spearpoint Task Force). Most
chapter detachments restrict the army to their chapter ("it cannot include any ADEPTUS ASTARTES units drawn from any
other chapter").

**Datasheets** (166 in the twelve catalogues' own folders): 11 don't load (eight hulls without a footprint: the Baal
Predator, Astraeus, Drop Pod, Invader ATV, Land Raider, Land Raider Crusader and Redeemer, Thunderhawk Gunship; the
Captain on Bike's and Kaius Konorius' "-" bases; the Wolf Guard Headtakers' Hunting Wolves without a profile), and **70
load without list building** (BSData forms the fetch tool doesn't read yet). The Space Marines' Crucible datasheets
(answer 5 of batch 4.2: out) are counted apart.

### 7.2 The block cases still missing

The reader's "needs" are almost all built (section 5); what the Space Marines' texts need is in the clauses it doesn't
read, sorted here by subject (counts of distinct own texts that mention it; a text can be in several rows). The survey
milestone fixes the list.

| Missing | Texts (about) | Examples |
|---|---:|---|
| **Combat Doctrines:** a doctrine active per unit until your next Command phase, each selected once per battle (detachments add uses: "one additional time"), one active per unit, a unit's own doctrine (Strategic Acumen, Measured Strategist), always active (Codex Adept), only one allowed (Sanguinius' Fury), and "if the X doctrine is active for your unit" as a condition | 47 | Combat Doctrines, Codex Discipline, Assault Mastery, Encircling Jaws, Mission Tactics |
| **The army's selections for the battle:** Templar Vows at the start of the first battle round, the chapters' restriction on other chapters' units (muster), a Warlord's CP at the start of the battle round | 15 | Templar Vows, Legacy of the Angel, Transhuman Strategist |
| **Psychic levels** (Librarius: a psyker's level a battle round, each psychic ability's level) | 10 | Librarius, Chief Librarian, the [Psychic Abilities] entries |
| **Tokens and terrain:** a token set up at the start of the battle and used by a stratagem (Teleport Homer), a unit "within a terrain area" and "not set up this turn" (Entrenched), "those attacks do not prevent that unit from being hidden" | 10 | Teleport Homer, Adaptive Defence, Shadow Masters |
| **Weapon abilities changed:** [RAPID FIRE] up to the maximum range, a weapon ability's keyword list read from a rule ("[LETHAL HITS: CHARACTER/MONSTER/VEHICLE]") | 5 | Codex Fire-Patterns, Legendary Slayers |
| **Moves:** a surge move towards an objective instead of a unit, a pile-in or consolidation that needn't end closer | 8 | Fist of the God-Emperor, Suffer Not the Unclean to Live |
| **Attached units:** a Leader that can attach to this unit as if it were another (an Intercessor Squad's bodyguard list) | 2 | Attached Unit |
| Long tail (the survey names it) | 15-25 | Death Vision of Sanguinius, Curse of the Wulfen's forms, Combined Deployment's "assailed" |

Everything else (once-per-battle uses, triggers on destruction, Deep Strike and reserves, transports, mortal wounds,
battle-shock, eligibility after Advancing or Falling Back, Lone Operative and Stealth, CP, secured objectives) is batch
4.1's and 4.2's vocabulary.

### 7.3 The milestones (proposed)

Block first, as batch 4.2 was: the survey, the engine's new cases with test-only records, then the records by
detachment and datasheet, the allies, the long tail, the client and the bot, the review.

1. **M171: the survey and the design of batch 4.3** (xhigh, plan mode). Every text left classified by block, case and
   milestone (the reader's triage checked by hand), the new cases' vocabulary fixed (Combat Doctrines, the army's
   selections, psychic levels, tokens and terrain, weapon abilities changed), the long tail named. With it, the small
   fixes this review found: GCC 13's `-O3` false positive in `scenario_loader.cpp`, and the Crucible's reason in the
   coverage report (D-177 decisions 1 and 3).
2. **M172: the datasheets** (high). List building for the 70 Space Marines datasheets without it (and the ten Chaos
   Space Marines ones of section 6.4, by the same fetch-tool forms), the eight hulls' footprints from sourced sizes for
   the user's spot-check, the Captain on Bike's and Kaius Konorius' bases, the Headtakers' Hunting Wolves.
3. **M173: Combat Doctrines and the army's selections** (xhigh). The doctrines (per-unit state, once per battle each,
   extra uses, a unit's own, always active, the condition), Templar Vows, the chapters' restriction as a muster part
   (the builder, the muster checks, random rosters, the importer).
4. **M174: psychic levels, tokens, terrain and the other cases** (xhigh). Librarius' levels, a token set up at the
   start of the battle, the terrain-area and "not set up this turn" conditions, hidden after shooting, weapon abilities
   changed, a surge move to an objective, the moves that needn't end closer, a bodyguard list widened.
5. **M175: the shared detachments** (high): Gladius Task Force and the fifteen 1-DP forces (16 rules, 46 stratagems,
   29 enhancements).
6. **M176: the chapters' detachments, part 1** (high): Black Templars, Blood Angels, Dark Angels and Space Wolves (12
   detachments, about 90 texts).
7. **M177: the chapters' detachments, part 2** (high): Ultramarines, Imperial Fists, Iron Hands, Raven Guard,
   Salamanders, White Scars and Deathwatch (7 detachments, about 65 texts).
8. **M178: the shared datasheet abilities and army rules** (high): about 105 texts.
9. **M179: the chapters' datasheet abilities** (high): about 125 texts (Space Wolves, Dark Angels and Black Templars
   the most).
10. **M180: the allied units** (high), if answer 2 includes them: Agents of the Imperium and the Imperial Knights
    library (about 90 texts).
11. **M181: the long tail** (xhigh), split as M168 was if it runs long.
12. **M182: the client and the bot** (xhigh): words for every new case, the doctrines and psychic levels in the
    client, the bot's answers to the new decisions (a doctrine, a vow, a token), and the chooser's time at Strike Force
    (section 4, answer 6).
13. **M183: the review** (high): coverage, a game with each of the 35 detachments, the soak, the reader re-measured,
    batch 4.4 (Necrons) proposed.

### 7.4 What "done" means

The roadmap's "a faction is done when", for Space Marines with the chapters:
- every datasheet loads (Crucible excepted) and has list building, and every datasheet ability, army rule, detachment
  rule, enhancement and stratagem the twelve catalogues offer is applied, by a record or a hand-written rule, and tested
  (`AR_<Rule>`), the allied units' rules too if answer 2 includes them;
- with army rules on, a bot-against-bot game with each of the 35 detachments runs to the end clean, and the soak with
  army rules on stays clean for every faction;
- with army rules off every game plays byte for byte as before (the identity set), and the army-rules identity set is
  re-recorded where play changes by design;
- the coverage table shows nothing "not applied" in the twelve catalogues but the Crucible and the rules not in play.

### 7.5 Risks

- **Volume.** About 490 own texts (and about 90 allied), like batch 4.2's 549; 35 detachments against 27. Most texts
  reuse batch 4.2's vocabulary; Combat Doctrines touch 47 of them, so M173 is on the critical path.
- **Twelve catalogues.** A chapter's detachment or datasheet is offered by one catalogue, a shared one by all twelve;
  the records are keyed by source key, so one record covers every catalogue, but the muster checks (a chapter's
  restriction, the army faction's chapter keyword) are per catalogue.
- **The bot's time.** Section 4: the chooser's turn playouts are the slowest decisions with big armies; Space Marines
  add a doctrine choice every Command phase.
- **The texts.** BSData's and Wahapedia's texts differ in places (stratagems are Wahapedia's only); a record follows its
  source.
- **Hulls.** Eight Space Marines hulls need sourced sizes and the user's spot-check.
- **Build time and disk.** A Release build of the arena alone took about an hour at `-j3` on four cores.

## 8. The open questions (answered by the coordinator under the project's standing rule)

*Answered by the coordinator on 2026-12-20, every recommendation taken (1a, 2a, 3a, 4-5 yes, 6a, 7-8 yes); batch 4.3 is
planned in `PLAN.md` with the rulings.*

1. **Batch 4.3's scope: the twelve Space Marines catalogues in one batch, block first?**
   - (a) Yes, as section 7.3 (13 milestones).
   - (b) Space Marines' shared rules first, the chapters in a later batch.
   - *Recommendation: (a).* The chapters' texts reuse the shared blocks (doctrines above all), and the user's order names
     "Space Marines, with the chapters".
2. **The allied units' rules in the Space Marines catalogues** (Agents of the Imperium 56 texts, the Imperial Knights
   library 35).
   - (a) Include them (M180), as batch 4.2 included Chaos Space Marines' allies (the user's answer 2 of 2026-12-14).
   - (b) Leave them to their own factions (the Imperial Knights are fifth in the order; Agents of the Imperium has no
     place in it yet).
   - *Recommendation: (a),* by batch 4.2's precedent: a Space Marines army takes them, and the Imperial Knights library's
     records then serve the Knights' batch too.
3. **The datasheets** (11 that don't load, 70 without list building, and the ten Chaos Space Marines ones without).
   - (a) In batch 4.3 (M172): the fetch tool's forms and sourced hull footprints for the user's spot-check.
   - (b) Only the Space Marines' own.
   - *Recommendation: (a);* the ten are the same fetch-tool forms (unit-level icons, model counts by modifier).
4. **The Crucible** (Space Marines' Crucible army rule and datasheets): out, as in batch 4.2 (answer 5), with the
   report's reason fixed in M171. *Recommendation: yes.*
5. **The sentence-form reader:** kept as triage only, re-run at batch 4.3's review (section 5). *Recommendation: yes.*
6. **The bot's time at Strike Force** (section 4).
   - (a) M182 bounds the chooser's turn playouts by a budget (fewer playouts or a shorter horizon for large armies),
     measured so the bot plays no fewer rules (D-162's priority).
   - (b) Leave it.
   - *Recommendation: (a);* the window decisions are half the bots' thinking and every one of the slowest (section 4).
7. **The own decisions of D-163 to D-176** (section 6.1): accepted, the shortlist kept open under "Open for the user".
   *Recommendation: yes;* none blocks batch 4.3.
8. **The GCC 13 `-O3` build fix and the Crucible's reason** in M171 (a code change each, so its full `ctest`).
   *Recommendation: yes.*
