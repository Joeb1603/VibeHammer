# Batch 4.3 review: the cards read against their sources, what was checked, the reader re-measured, the bot's decision times (2026-12-26)

M183 (D-209) ends batch 4.3 (M171–M182b) of the roadmap's Phase 4, army rules as data (`PLAN.md`, "Batch 4.3: Space
Marines with the chapters"). It reads every batch 4.3 rule card against its source text and fixes the words that
misread a record (the one code change: the client's card words, tested), regenerates the coverage table, runs the soak
with army rules on, cites the bug hunt's games with each of the 35 detachments, measures the bot's decision times on
Space Marines rosters at Strike Force, re-measures the sentence-form reader, re-checks the client's player-facing text
since M182a's check, and gathers what is open. It does **not** propose batch 4.4: Necrons are planned and running
(M184, D-210), by the coordinator's note of 2026-12-26.

## 1. What batch 4.3 delivered, milestone by milestone

| Milestone | Decision | Delivered |
|---|---|---|
| M171 | D-178 | The survey (587 texts not applied in the twelve catalogues and the 22 of the 11 datasheets that didn't load, by block case and record milestone: `docs/dev/coverage/batch43_survey.{md,json}`), the case vocabulary of M173-M174b, the coordinator's five rulings, the Crucible's records (`"not_in_play": {"crucible": true}`), GCC 13's `-O3` false positive fixed. |
| M172 | D-179 | The datasheets: the fetch tool's new list-building forms (139 more datasheets with list building, 739), eight hull footprints, three correction kinds (`drop_links`, `rule_name`, `unit_characteristic`), 8 of the 11 datasheets loading, the V1 scenarios on a frozen Intercessor Squad. |
| M173 | D-180 | Combat Doctrines (a definition, the doctrine step, active / never / extra selections, the filter's `"doctrine"`), `"army_includes"`, the chapters' `"cannot_include"` and Deathwatch Allies. |
| M174 | D-187 | Psychic levels and the psychic roll, terrain features and entrenched units, hidden, tokens set up anywhere (Rapid Ingress' cost change), an objective's state, S against T, saves against Psychic Attacks or some attackers, a redeploy of up to D3 units. |
| M174b | D-189 | Moves (a surge to an objective, a move ending in range, MOBILE granted), transports (assault and shock disembarks, transport spaces, a rule's embark and disembark), actions, weapons (abilities removed, [BLAST] and [CLEAVE] granted, Range modified, a weapon added), re-rolls of A and hazard rolls. |
| M175 | D-191 | Gladius Task Force and the fifteen 1-DP forces: 108 records. |
| M176 | D-192 | Black Templars', Blood Angels', Dark Angels' and Space Wolves' twelve detachments: 90 records. |
| M177 | D-193 | Ultramarines', Imperial Fists', Iron Hands', Raven Guard's, Salamanders', White Scars' and Deathwatch's detachments with Thief of Secrets: 66 records. |
| M178 | D-195 | The shared datasheet abilities, army rules and Combat Doctrines: 115 records. |
| M179 | D-196 | The chapters' datasheet abilities: 145 records; a model's transport spaces in `army_problems`. |
| M180 | D-197 | The allied units' rules (Agents of the Imperium, Imperial Knights library): 81 records. |
| M181 | D-198 | The long tail, part 1: 12 records (Tactical Focus, DEVOUT PUSH, ...) and three fixes to earlier records. |
| M181b | D-199 | The long tail, part 2: Combat Embarkation, Old Greymanes' and Let Loose the Wolves' splits, Captain of the Honour Guard's Support, Assigned Agents, ...; a reopened window (format 9). |
| M181c | D-200 | The last datasheets' list building (42 more, 781 in all), an allied unit's points in another catalogue's army. |
| M182a | D-201 | The client: a choice's options in words, Combat Doctrines and psychic levels in the datasheet window and sidebar, the "Attached to" control, and the check of the client's claims brought forward from this milestone. |
| M182b | D-202 | The bot: batch 4.3's positional answers (`rule_answers`), Pile In weighed, the playouts' fight moves and units off the battlefield, the chooser's budget (ruling 6); its follow-up the Combat Doctrines answers. |
| M183 | D-209 | This review. |

In all, 636 record files ship in the fourteen folders of batch 4.3 (Space Marines 231, the eleven chapters 317, Agents
of the Imperium 48, Imperial Knights library 40), each tested as `AR_<Rule>` and worded by the client (`M169_Cards`).

Batch 4.3's "Done when", item by item:
- **Every datasheet of the twelve catalogues loads (Crucible excepted) and has list building:** not yet: 164 of 166
  load (the Drop Pod and the Invader ATVs wait for a sourced footprint) and 138 have list building (23 more and the
  three Crucible ones without). The coordinator's note of 2026-12-26 leaves them to the thread of PR 183 (M181d) and its
  next pull request, "the last 31 datasheets".
- **Every rule they offer is applied and tested, the allied units' included:** yes (section 3), and every card now
  reads its record (section 5).
- **With army rules on, a bot-against-bot game with each of the 35 detachments runs to the end clean:** yes: the bug
  hunt's 70 games (each detachment on the house mission and on the pack, Strike Force, save / load / round-trip / undo
  checks at random points), all clean after D-272 (a stalled casualty order) and D-273 (16! allocation orders) were
  fixed, and this review's 35 more on the bot with PR 191's Combat Doctrines answers, all clean (section 2).
- **The soak with army rules on stays clean for every faction:** yes, 36 of 36 on each mission (section 2).
- **With army rules off every game plays byte for byte as before; the army-rules identity set re-recorded where play
  changes by design:** yes, by each milestone (D-202 section 6: both identity sets with M182b's keys at 0 identical to
  M181b's reference; `ar_matrix` re-recorded at the defaults). This review changes only the client's words.
- **The coverage table shows nothing "not applied" in the twelve catalogues but the Crucible and the rules not in
  play:** yes (section 3).
- **The review has proposed batch 4.4:** not needed (M184 merged as PR 180).

## 2. What was checked

On the Release `wh40k_bot_arena`, `wh40k_datasheet_check` and test programs built from `main` at b5431d5 (M182b's
merge) with this review's changes, Linux, GCC 13 `-O3` with lld (D-290), merged with `main` at 4345b4b before the full
`ctest`.

- **The coverage table regenerated** (`python3 tools/fetch_bsdata.py --all --checker
  build/rel/src/tools/wh40k_datasheet_check`): nothing changed in `data/` or the reports (1,086 datasheets converted,
  1,003 load, 781 with list building; 10,671 rules).
- **The 35 detachments:** the bug hunt's games of 2026-12-26 (D-270-D-273; their table is in the project's handoffs,
  `m183_detachment_games.md`): 70 of 70 played to the end, no rejected action, revert or fallback, every save, load,
  JSON round-trip, undo and `legal_actions` check equal. Side A a random legal Strike Force roster of the detachment's
  catalogue holding the detachment (at least 1,400 points), side B Tyranids, Chaos Space Marines or a random faction.
  Not covered there (its notes): only the bot's default choices, one seed each. On the coordinator's note those games
  ran before PR 191 (the bot's Combat Doctrines answers), so this review played one more game per detachment on the
  build with it: **35 of 35 finished, no rejected action, revert or fallback** (D-209 section 1; the table in section
  4). The bot made a Combat Doctrine active in each game that has them: the devastator doctrine in 24 of the 26 first
  battle rounds read, then mostly the assault doctrine as the armies close (7 of 12 in battle round 2), the tactical
  doctrine twice; Strategic Acumen's extra doctrine on one unit, mostly the assault doctrine.
- **The soak with army rules on** (`--soak 1 --army-rules 1`, both missions, on the
  build before PR 191): 36 faction rows, 36 rosters drawn, built, saved and loaded, 36 of 36 house games and 36 of 36
  mission-pack games clean (no rejected action, revert or fallback); 3 datasheet rows left out for Phase 4 (D-144);
  23 minutes on one core.
- **The client's claims since M182a's check** (D-201 section 5): the playtest's client changes (D-281, D-282: the
  roll-off's names, "Winner:", a move's limit from core's `max_move_distance_mm`, "Not again this phase", a secondary
  card a row per line) read core or the session, none claims a rule; nothing stale.
- **The decision times:** section 4.

## 3. The coverage numbers

| | Rules | By the engine | By records | Hand-written | Not in play | Not applied |
|---|---:|---:|---:|---:|---:|---:|
| After batch 4.2 (M170) | 10,518 | 733 | 1,684 | 52 | 57 | 7,992 |
| `main` on 2026-12-26 (batch 4.3, with batches 4.4-4.6's first milestones) | 10,671 | 733 | 6,487 | 342 | 242 | 2,867 |

The 153 more rules are the datasheets batches 4.3-4.6 made load; a shared record counts in every catalogue that offers
its rule (the twelve Space Marines catalogues share most of theirs), which is why 1,303 record files apply 6,487
entries. The hand-written ones are mostly the inert names (`rule_listed`, `warlord_listed`, `transport_listed`,
`limit_listed`, `muster_listed`, ...) in every catalogue that offers them.

The twelve catalogues, applied / rules (not in play counted in neither):

| Catalogue | Army rules | Datasheet abilities | Wargear abilities | Detachment rules | Enhancements | Stratagems | Core abilities |
|---|---|---|---|---|---|---|---|
| Space Marines | 24 / 24 | 199 / 199 | 10 / 10 | 16 / 16 | 33 / 33 | 52 / 52 | 25 / 25 |
| Black Templars | 24 / 24 | 222 / 222 | 10 / 10 | 19 / 19 | 41 / 41 | 64 / 64 | 25 / 25 |
| Blood Angels | 26 / 26 | 218 / 218 | 10 / 10 | 19 / 19 | 41 / 41 | 64 / 64 | 25 / 25 |
| Dark Angels | 24 / 24 | 229 / 229 | 13 / 13 | 19 / 19 | 41 / 41 | 64 / 64 | 28 / 28 |
| Deathwatch | 24 / 24 | 199 / 199 | 10 / 10 | 16 / 16 | 36 / 36 | 54 / 54 | 25 / 25 |
| Imperial Fists | 24 / 24 | 203 / 203 | 10 / 10 | 17 / 17 | 37 / 37 | 58 / 58 | 25 / 25 |
| Iron Hands | 24 / 24 | 204 / 204 | 10 / 10 | 17 / 17 | 37 / 37 | 58 / 58 | 25 / 25 |
| Raven Guard | 24 / 24 | 203 / 203 | 10 / 10 | 17 / 17 | 37 / 37 | 58 / 58 | 25 / 25 |
| Salamanders | 24 / 24 | 203 / 203 | 10 / 10 | 17 / 17 | 37 / 37 | 58 / 58 | 25 / 25 |
| Space Wolves | 28 / 28 | 232 / 232 | 12 / 12 | 19 / 19 | 41 / 41 | 64 / 64 | 26 / 26 |
| Ultramarines | 25 / 25 | 219 / 219 | 10 / 10 | 17 / 17 | 37 / 37 | 58 / 58 | 25 / 25 |
| White Scars | 24 / 24 | 203 / 203 | 10 / 10 | 17 / 17 | 37 / 37 | 58 / 58 | 25 / 25 |

Each has 10 rules not in play (D-163's nine, the Crucible's; D-178). Of the Agents of the Imperium catalogue's own
rules, the 51 not applied are its detachments' (5 rules, 16 enhancements, 30 stratagems): not offered to a Space Marines
army, so outside batch 4.3 (ruling 2: the allied units' datasheets' rules only).

## 4. The bot's decision times at Strike Force

D-202 section 5 (M182b's follow-up) measured the chooser's budget (20,000 unit-steps): on four Strike Force games 95%
of the decisions the chooser weighed fit in it, and the same Space Marines game took 346 s of thinking with the budget
against 556 s without, its slowest decision 8.6 s against 17.8 s, with the same rule uses. Batch 4.2's review had found
the slowest decisions at 30-43 s (the chooser's turn playouts in reaction windows, large armies, battle round 1).

This review's runs, on the 35 detachment games (D-209 section 1: Strike Force, army rules on, the house mission and the
pack in turn, three games at once on four cores):

| Decisions | Count | p50 | p95 | p99 | Slowest | Over 1 s | Over 5 s | Thinking in all |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Side A (the Space Marines) | 11,696 | 0.21 ms | 706 ms | 2.8 s | 15.5 s | 431 | 37 | 28 min |
| Both sides | 20,029 | 0.24 ms | 583 ms | 2.5 s | 20.3 s | 619 | 47 | 42 min |

The slowest decisions fall in the five-round pack games of large armies (Inner Circle Task Force 15.5 s, Gravis
Linebreaker Force 13.8 s, Deathwatch Support 9.5 s); the slowest of all, 20.3 s, was the Tyranids' side. A whole game
took from 1 s (an early wipe-out) to 4.5 minutes. The slowest game was played again with each decision's line (the Dark Angels' Inner
Circle Task Force against Tyranids on the pack; on `main` at 9951553, beside the full `ctest`, so its times run about a
third higher): the slowest decisions are the chooser's playouts in reaction windows it then declines (D-156, D-202):
"No Smokescreen" in battle round 1 (19.9 s), "No stratagem" after another unit's roll, and three windows in a row of the
Land Raider's Power of the Machine Spirit (9-13 s each), then the Tyranids' Fire Overwatch with Will of the Hive Mind's
cost change (18.9 s). The 26 declined windows over 1 s took 130 s of the game's 340 s of thinking. A tighter
`chooser_budget` would cut every window, the ones the chooser takes too; the review recommends a fix instead (section
6): skip the playouts of a window whose answers the policy already prices at no gain, or share the decline's playouts
across the windows of one moment. That is within batch 4.2's review's 30-43 s for the slowest decision
and in line with D-202 section 5's 8.6 s for one game; nothing here asks for a change, and the bot's time stays a
Phase 5 item (ruling 6).

Each game (VP and the round reached; a house game ends early on a wipe-out, a pack game plays five rounds):

| Catalogue | Detachment | Mission | Opponent | Round | Winner | VP A/B | Side A p95 / max (ms) | Wall (s) |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| black_templars | Fist of the God-Emperor | house | Tyranids | 4 | B | 16/27 | 69.4 / 194 | 6 |
| black_templars | Marshal's Household | pack | Tyranids | 5 | A | 61/4 | 518.7 / 1904 | 47 |
| black_templars | Vow-Sworn Crusaders | house | Astra Militarum | 2 | A | 19/3 | 124.4 / 468 | 5 |
| blood_angels | Angelic Inheritors | pack | Tyranids | 5 | A | 72/11 | 279.2 / 1837 | 51 |
| blood_angels | Encarmine Speartip | house | Tyranids | 5 | B | 45/80 | 1168.2 / 3325 | 165 |
| blood_angels | Wrath of the Doomed | pack | Tyranids | 5 | A | 54/20 | 122.3 / 916 | 11 |
| dark_angels | Darkflight Pursuit | house | Astra Militarum | 4 | A | 33/20 | 12.9 / 249 | 1 |
| dark_angels | Inner Circle Task Force | pack | Tyranids | 5 | A | 48/29 | 1518.4 / 15540 | 267 |
| dark_angels | Wrath of the Rock | house | Tyranids | 4 | A | 86/12 | 1395.5 / 5271 | 122 |
| deathwatch | Black Spear Task Force | pack | Tyranids | 5 | A | 57/0 | 69.3 / 1082 | 7 |
| imperial_fists | Ceramite Sentinels | house | Astra Militarum | 2 | A | 22/2 | 72.6 / 159 | 2 |
| iron_hands | Medusa's Wrath | pack | Tyranids | 5 | A | 52/27 | 1050.2 / 7303 | 197 |
| raven_guard | Shadowmark Talon | house | Tyranids | 3 | B | 10/24 | 231.0 / 2386 | 9 |
| salamanders | Forgefather's Seekers | pack | Tyranids | 5 | A | 60/12 | 392.0 / 4522 | 66 |
| space_marines | Assault Brethren | house | Astra Militarum | 2 | A | 27/2 | 209.2 / 1277 | 10 |
| space_marines | Deathwatch Support | pack | Tyranids | 5 | B | 34/72 | 954.7 / 9546 | 217 |
| space_marines | Devastator Brethren | house | Tyranids | 5 | A | 73/52 | 782.6 / 4934 | 142 |
| space_marines | Gauntlet Task Force | pack | Tyranids | 5 | B | 46/80 | 1681.1 / 6508 | 238 |
| space_marines | Gladius Task Force | house | Astra Militarum | 2 | A | 13/0 | 236.4 / 489 | 6 |
| space_marines | Gravis Linebreaker Force | pack | Tyranids | 5 | A | 63/44 | 1603.1 / 13846 | 250 |
| space_marines | Gravis Siege Force | house | Tyranids | 5 | A | 77/67 | 611.7 / 2517 | 117 |
| space_marines | Ironclad Champions | pack | Tyranids | 5 | B | 21/77 | 343.5 / 6337 | 41 |
| space_marines | Ironstorm Spearhead | house | Astra Militarum | 5 | A | 52/6 | 101.2 / 546 | 11 |
| space_marines | Phobos Shadow Force | pack | Tyranids | 5 | B | 20/77 | 672.5 / 2073 | 46 |
| space_marines | Phobos Shock Force | house | Tyranids | 5 | A | 25/8 | 26.4 / 46 | 1 |
| space_marines | Stormlance Task Force | pack | Tyranids | 5 | B | 20/38 | 61.1 / 232 | 3 |
| space_marines | Tactical Brethren | house | Astra Militarum | 3 | A | 50/8 | 245.4 / 1011 | 21 |
| space_marines | Tacticus Attack Force | pack | Tyranids | 5 | A | 60/27 | 948.3 / 5052 | 172 |
| space_marines | Tacticus Firestorm Force | house | Tyranids | 3 | A | 20/16 | 33.2 / 164 | 1 |
| space_marines | Terminator Storm Force | pack | Tyranids | 5 | B | 37/74 | 574.2 / 3688 | 92 |
| space_wolves | Champions of Fenris | house | Astra Militarum | 2 | A | 11/3 | 32.0 / 125 | 1 |
| space_wolves | Saga of the Beastslayer | pack | Tyranids | 5 | B | 21/69 | 1175.6 / 6718 | 111 |
| space_wolves | Saga of the Great Wolf | house | Tyranids | 5 | A | 63/22 | 693.5 / 4929 | 92 |
| ultramarines | Blade of Ultramar | pack | Tyranids | 5 | B | 9/80 | 759.9 / 4219 | 29 |
| white_scars | Spearpoint Task Force | house | Astra Militarum | 1 | A | 6/0 | 121.3 / 152 | 2 |

## 5. The cards read against their sources

D-209 section 2 has the method and the table. In short: the 636 records of the fourteen catalogues were read against
their source texts, card by card, batch by batch. **The records were right.** About twenty of the card words' generic
phrases were not: each dropped or inverted a condition the record holds, so a card could tell the player the opposite
of what the engine plays (Breaching Team's re-roll of 1s "against a unit within range of an objective marker" for one
*not* within range; Master of Wolves' Howling Onslaught read inside a "none of" list; Malefic Wardings' save against
Psychic Attacks as "its [PSYCHIC] weapons"; Supreme Commander "cannot be your Warlord" where Guilliman must be). Each
phrase is fixed once for every record that uses it and tested (`D209_Cards`); the words of 316 of the 1,694 cards of
every faction changed (158 of batch 4.3's), no record's meaning.

## 6. Open items, in one place

Listed by this review, none blocking:
1. **Card words, cosmetic** (D-209 section 2): a destroy step's "Select one or more model (Cenobyte Servitor)s"
   (Faithful Cenobytes, Exploding Horrors); Pious Fervour's doubled "within 6\""; a choice's option named by number
   ("option 3 of its templar vow choice") where its name is known; Inner Circle's and Masters of Shadow's "a named
   stratagem" (the client has no Wahapedia stratagem names: a name in the record or the inventory would do it); Martial
   Pride's consolidation without its "end engaged" condition; Forgefather's "[MELTA 2]" read as any [MELTA X]; "Select
   1 your slowed unit".
2. **Stand Unyielding and Storm and Secure** secure every objective their unit is in range of where the text selects
   one (D-187's `"select": true` would be exact).
3. **The last datasheets:** the Drop Pod and the Invader ATVs (footprints) and 23 without list building: PR 183's
   thread (M181d) by the coordinator's note.
4. **From D-202 section 7:** Primarch of the First Legion's option sets and Singular Purpose's mixed choices take the
   first listed answer (`rule_choices` off); the bot's attach plan reads the datasheets' bodyguards, not
   `roster_bodyguards`.
5. **The footprints awaiting the user's spot-check:** M172's eight hulls (D-179) with the earlier ones (D-138, D-146,
   D-170, D-172).
6. **The chooser's time in declined windows** (section 4): in the slowest game the playouts of windows the chooser then
   declined took 38% of the bot's thinking. Recommended fix for Phase 5's bot work (ruling 6), not a tighter budget:
   skip a window whose answers the policy prices at no gain, or share one decline baseline across a moment's windows.

## 7. The sentence-form reader, re-measured

`--as-of m182` (D-209 section 3) adds what batch 4.3 built of the forms' "needs" ([BLAST] and [CLEAVE] granted, a
ranged weapon's Range modified, a hazard roll re-rolled or modified, Desperate Escape tests included).

| Set (distinct texts) | Distinct | Whole, M151's blocks | Whole, M169's blocks | Whole, M182's blocks | In part | Not at all |
|---|---:|---:|---:|---:|---:|---:|
| Every faction, not applied | 2,664 | | 471 | 474 (17.8%) | 1,988 | 201 |
| Space Marines, batch 4.3's survey (now applied) | 600 | 77 | 100 | 101 (16.8%) | 438 | 61 |
| Necrons, not applied | 200 | 31 | 42 | 42 (21.0%) | 148 | 10 |

The hand check (12 of the 101 drawn with seed 183): 9 would be the record batch 4.3 wrote; 3 wrong, each a named
mechanic the forms don't know (a Combat Doctrine, a redeploy read as a move, a muster cap). **No drafting tool**: about
13% of Space Marines' texts drafted right, far below D-157's "about half". The reader stays a triage tool.
