# Batch 4.5 review: Astra Militarum: what was checked, one record corrected, a stuck disembark fixed, the bot's Orders asked once, the reader re-measured, the bot's decision times (2026-12-28)

M212 (D-242) ends batch 4.5 (M200-M213) of the roadmap's Phase 4, army rules as data (`PLAN.md`, "Batch 4.5: Astra
Militarum"). It regenerates the coverage table, plays a bot game with each of the eleven detachments on both missions,
runs the soak with army rules on, measures the bot's decision times, re-measures the sentence-form reader, sweeps every
faction's records for a rule that belongs to one model (one corrected), fixes a disembark that never ended (section 2),
stops the bot weighing the same rule again for each OFFICER's Orders (section 4), and gathers what is open. It proposes no new
batch: Necrons (4.4) and the Knights (4.6) are planned, in part done, and paused by the coordinator's note of 2026-12-28.

## 1. What batch 4.5 delivered, milestone by milestone

| Milestone | Decision | Delivered |
|---|---|---|
| M200 | D-230 | The survey: 260 texts by case and record milestone (`docs/dev/coverage/batch45_survey.{md,json}`; M201 added row 261), the cases of M202-M204, the forms shared with the Necrons and the Knights. |
| M201 | D-231 | The datasheets' data: the BSData profile types the fetch tool skipped, for every faction (Orders, psychic and aura sections, Bondsman, C'tan Powers), four hull kits' footprints (Leman Russ, Baneblade, Chimera, Taurox), twelve infantry datasheets' list building, 35 records for the keys this added to finished catalogues. |
| M202 | D-232 | Orders: an Order's definition, an OFFICER's allowance, issuing one, and the blocks that change issuing; the bot issues them. |
| M203 | D-233 | Conditions, attacks and stratagems: cover from named models, a unit that was charged or disembarked, attacks within half range, a combined TARGET, close quarters by weapon, a rule granted by another, ... |
| M204 | D-234 | Death, transports and rolls: a Deadly Demise on an N+, shooting on death, transport spaces and embarking by a rule, a disembark after an Advance, ... |
| M205 | D-235 | The detachments' texts with no new case: 60 records. |
| M206 | D-236 | The army rules and datasheet abilities with no new case: 51 records. |
| M207 | D-237 | The Orders records: 48. |
| M208 | D-238 | The records of M203's and M204's cases: 33. |
| M209 | D-239 | The hulls' and non-weapon wargear's records: 42. |
| M210 | D-240 | The long tail: five records (Loyal Protector, Unit Composition, CALLOUS SACRIFICE, Deathstrike Missile), a unit that joins another, target markers, [PLASMA WARHEAD]. |
| M211a | D-241 | The bot: the Deathstrike's marker and missile, M203's attack facts in its odds, a stratagem that unlocks targets weighed with its shot. |
| M211b | D-244 | The client: Orders on the screens, the missile's circle and forecast, every card of the batch read against its text (25 phrases fixed), eight OFFICERs' records corrected. |
| M213 | D-243 | The transport capacities the data block couldn't hold, for 21 datasheets of every faction. |
| M212 | D-242 | This review. |

In all, 242 record files ship in `data/rules/imperium_astra_militarum/`, each tested as `AR_<Rule>` and worded by the
client.

Batch 4.5's "Done when", item by item:
- **Every Astra Militarum datasheet loads (Crucible excepted, and those without a sourced footprint) and has list
  building:** yes: of the library's 75 datasheets 69 load, and the 6 that don't are named in section 6; every one that
  loads has list building but the three Crucible ones. The catalogue offers 136 with its allies; the allies' five that
  don't load are the Sisters of Battle Immolator, the Sentry Gun, the Searchlight, the Breaching Robot and the Crucible's
  Enthroned Agent.
- **Every rule it offers is applied and tested:** yes (section 3). One option's text has no key yet, the Bullgryn Squad's
  Brute Shield (section 6).
- **A bot game with each of the eleven detachments runs clean with army rules on, and the soak stays clean:** yes
  (section 2).
- **With army rules off every game plays byte for byte as before:** yes, by each milestone (D-241 section 6: the
  identity set's 21 runs) and by this review's own run (section 2).
- **The coverage table shows nothing "not applied" but the Crucible and the rules not in play:** yes (section 3).

## 2. What was checked

On the Release `wh40k_bot_arena`, `wh40k_datasheet_check` and test programs built from `main` at 2394423 (M211b's merge)
with this review's changes (D-242), Linux, GCC 13 `-O3` with lld.

- **The coverage table regenerated** (`python3 tools/fetch_bsdata.py --all --checker
  build/release/src/tools/wh40k_datasheet_check`): nothing changed in `data/` or the reports (1,087 datasheets converted,
  1,036 load, 885 with list building; 11,825 rules).
- **The 22 detachment games** (D-242 section 1: each detachment on the house mission and on the pack, Strike Force, a
  random roster against Tyranids, Chaos Space Marines or Space Marines): all 22 finish after battle round 5, with no
  rejected action, revert or fallback, and every save, load, JSON round trip, `legal_actions` and undo check equal. **One of
  them never ended at first:** a Tyranid unit that had to leave its transport on arrival had no legal spot, and the step
  asked for ever (for a human player too). Fixed in the engine (D-242 section 5) and that game played again to the end.
- **The soak with army rules on** (`--soak 1 --army-rules 1`, Strike Force, both missions, run in parts by faction): 36
  factions' rosters drawn, built, saved and loaded, and 72 of 72 games clean (36 on each mission), with no rejected action,
  revert or fallback.
- **The unchanged games:** the identity set (`docs/dev/bot_arena.md`), 21 runs, seven of them with army rules on, against
  M207's main. The first 20 runs, 835 games, are identical game for game; the last one (`ar_matrix`, 75 games) was still
  running when this was written.
- **A rule that belongs to one model** (D-242 section 2): the 1,806 record files of every faction. One was wrong:
  Syll'esske's Delightful Agonies ("The first time this model is destroyed ...") was spent on the first Daemonette of the
  unit Syll'esske leads. Corrected and tested.
- **The records and cards:** M211b read all 242 against their texts (D-244); none has changed since. The review read 18
  records and 21 other cards again, drawn at random: all right, with the wording nits of section 6.
- **The keywords:** every datasheet's in BSData against Wahapedia's: nothing missing (D-242 section 1).
- **The client's claims:** D-244 section 7 checked them; the client hasn't changed since.

## 3. The coverage numbers

| | Rules | By the engine | By records | Hand-written | Not in play | Not applied |
|---|---:|---:|---:|---:|---:|---:|
| After batch 4.3 (M183) | 10,671 | 733 | 6,487 | 342 | 242 | 2,867 |
| `main` on 2026-12-28 (batch 4.5, with what batches 4.4 and 4.6 have done) | 11,825 | 749 | 7,574 | 426 | 512 | 2,564 |

Most of the 1,154 more rules are the texts M201 taught the fetch tool to read and the datasheets that load since.

The Astra Militarum catalogue, applied / rules (not in play counted in neither):

| Army rules | Datasheet abilities | Wargear abilities | Detachment rules | Enhancements | Stratagems | Core abilities |
|---|---|---|---|---|---|---|
| 15 / 15 | 235 / 235 | 50 / 50 | 16 / 16 | 38 / 38 | 57 / 57 | 23 / 23 |

392 by records, 18 hand-written, 24 by the engine. 26 are not in play: 16 need an Imperial Knights army (D-173) and 10 are
the Crucible's (D-178).

## 4. The bot's decision times at Strike Force

This review's runs, on the 22 detachment games (three at once on four cores, for part of the time with the soak beside
them, so a little high):

| Decisions | Count | p50 | p95 | p99 | Slowest | Over 1 s | Over 5 s | Thinking in all |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Side A (Astra Militarum) | 10,290 | 0.34 ms | 1.8 s | 7.0 s | 33.1 s | 871 | 154 | 62 min |
| Both sides | 21,728 | 0.31 ms | 1.5 s | 5.9 s | 33.1 s | 1,589 | 278 | 114 min |

Slower than Space Marines in batch 4.3's review (p95 0.7 s, the slowest 15.5 s): every game here lasts five battle rounds,
and these armies are larger. Two causes were found:

- **Orders asked again and again (fixed).** The bot weighed the Command phase's other rules before each OFFICER's Orders: up to
  two minutes in one Command phase. It now issues its Orders first (D-242 section 3). The first five games' thinking went
  from 33 to 19 minutes (the first run shared the machine with a build, so part of that is the machine) with the same VP.
- **Windows the bot declines (M214).** 54 of the 114 minutes went on windows it then declined, 50 of them on the 629 such
  windows over a second; 34 minutes were windows at the start of a phase, the slowest decisions of all. This is batch 4.3's
  review's item again, and larger. By the coordinator's ruling it is the next milestone (M214, `PLAN.md`).

Each game (every one plays five battle rounds):

| Detachment | Mission | Opponent | Winner | VP A/B | Side A p95 / max (ms) | Wall (s) |
| --- | --- | --- | --- | --- | --- | --- |
| Combined Arms | house | Tyranids | A | 93/49 | 1775 / 18674 | 334 |
| Bridgehead Strike | house | Chaos Space Marines | A | 77/57 | 716 / 6225 | 103 |
| Siege Regiment | house | Space Marines | A | 93/78 | 1289 / 5911 | 344 |
| Mechanised Assault | house | Tyranids | A | 81/42 | 2175 / 11297 | 321 |
| Hammer of the Emperor | house | Chaos Space Marines | A | 74/62 | 839 / 10088 | 178 |
| Recon Element | house | Space Marines | B | 75/81 | 1669 / 8745 | 409 |
| Grizzled Company | house | Tyranids | B | 40/100 | 2300 / 23128 | 201 |
| Steel Hammer | house | Chaos Space Marines | A | 83/30 | 2343 / 16061 | 177 |
| Armoured Infantry | house | Space Marines | A | 85/55 | 1781 / 12557 | 218 |
| Abhuman Auxiliaries | house | Tyranids | A | 60/57 | 632 / 4023 | 84 |
| Designation Force | house | Chaos Space Marines | B | 52/81 | 2340 / 18668 | 846 |
| Combined Arms | pack | Tyranids | B | 57/85 | 3137 / 16036 | 545 |
| Bridgehead Strike | pack | Chaos Space Marines | A | 84/64 | 1019 / 10987 | 190 |
| Siege Regiment | pack | Space Marines | A | 74/39 | 2297 / 20250 | 548 |
| Mechanised Assault | pack | Tyranids | A | 55/46 | 193 / 2979 | 33 |
| Hammer of the Emperor | pack | Chaos Space Marines | B | 18/82 | 1429 / 21680 | 351 |
| Recon Element | pack | Space Marines | B | 12/90 | 1920 / 18464 | 439 |
| Grizzled Company | pack | Tyranids | A | 71/60 | 2331 / 11771 | 234 |
| Steel Hammer | pack | Chaos Space Marines | B | 35/78 | 1666 / 12566 | 328 |
| Armoured Infantry | pack | Space Marines | B | 34/76 | 1563 / 14725 | 307 |
| Abhuman Auxiliaries | pack | Tyranids | B | 30/69 | 713 / 7091 | 207 |
| Designation Force | pack | Chaos Space Marines | B | 49/56 | 3140 / 33086 | 516 |

## 5. What the bot does with the batch's rules

In the 22 games of section 2:

- **Orders:** Voice of Command was used in every game (229 times), and 145 Orders were issued: Take Aim! 102, Fix Bayonets!
  17, Duty and Honour! 11, Move! Move! Move! 7, Take Cover! 6, First Rank, Fire! Second Rank, Fire! 2. Many uses issue nothing, because the OFFICER has nobody to order (section 6, item 5).
- **The Deathstrike** was in six games. Its marker was placed or moved 17 times and its missile fired in three of them (battle
  rounds 2, 3 and 5). In the other three the marker went to a new spot every turn: the enemy bot walks out of its reach,
  and the bot waits for a better shot until the battle is over. The marker still drives the enemy off a spot, and M211a measured
  the bot better with it, but holding a once-per-battle missile into the last rounds is worth a look in Phase 5.
- **CALLOUS SACRIFICE** was not used: it needs an enemy engaged with one of its units and a shot worth the models it costs.
- **TRANSPORTs:** units got out 19 times at the first chance and got in twice (Mount Up!), as D-113 has the bot play them.
- **Results:** the Astra Militarum won 12 of the 22, 8 of 11 on the house mission and 4 of 11 on the pack. Random rosters, one seed each:
  not a balance measurement.

## 6. Open items, in one place

None blocking.

1. **Brute Shield:** the Bullgryn Squad's 4+ invulnerable save option. The fetch tool tells options apart by their weapons
   only, so it never becomes an option of its own (D-239 section 4). Left out here by the coordinator's ruling: its own
   small piece later, for every faction (`cross_faction_followups.md` in the project's handoffs).
2. **Datasheets without a sourced footprint:** the Rogal Dorn Battle Tank and Commander, the Cyclops, the Hippogriff AFV
   and the Centaur RSV; ten survey rows wait for them. No published measurement was found (M201's search).
3. **The Aegis Defence Line** is out with the z axis (D-240 section 6).
4. **Weapon ranges a record changes** are not read in the bot's estimates of what a unit could shoot after a move (D-241
   section 2); the shots themselves use the real range.
5. **Voice of Command is offered when it can order nobody** (a Krieg Command Squad has no REGIMENT unit near): the rule is
   used and ends with nothing done. Harmless; a fix would change which windows open in every game with Orders.
6. **"Offer stratagems" off declines issuing Orders too** (D-244 section 6); the setting's tooltip says so.
7. **Not in play:** the Crucible's records and the 16 rules that need an Imperial Knights army.
8. **Card words, cosmetic:** Signal Flares' "as your new designated that no earlier selection of this rule still holds",
   Daring Recon's "as your new daring recon", Vox-Relay's repeated "it can also issue Orders to", and the long lists of
   model types (the Death Korps' medi-pack).
9. **The chooser's time in declined windows** (section 4): M214, the next milestone.
10. **The Deathstrike's missile held to the end** (section 5): Phase 5's bot work.
11. **The footprints awaiting the user's spot-check:** M201's four kits, with the earlier ones (D-138, D-146, D-170,
    D-172, D-179, D-211, D-251).

## 7. The sentence-form reader, re-measured

Batch 4.5 built none of what the frozen forms still need, so `--as-of m182` measures it too (D-242 section 3).

| Set (distinct texts) | Distinct | Whole, M151's blocks | Whole, M182's blocks | In part | Not at all |
|---|---:|---:|---:|---:|---:|
| Every faction, not applied | 2,397 | | 401 (16.7%) | 1,820 | 176 |
| Astra Militarum, batch 4.5's survey (now applied) | 242 | 49 | 56 (23.1%) | 158 | 28 |

The hand check (12 of the 56 drawn with seed 212): 8 would be the record batch 4.5 wrote, 3 wrong, 1 the Crucible's. **No
drafting tool**: about 15% of Astra Militarum's texts drafted right, far below D-157's "about half". The reader stays a
triage tool.
