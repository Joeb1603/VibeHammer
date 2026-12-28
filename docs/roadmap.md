# Roadmap: from today's engine to a full game with any army

Written 2026-11-20, after M89; brought up to date after M91 (M90 added 24.18 [IGNORES COVER], D-091), for
M92–M95 in Phase 0, and for Phase 1 from M99 on (the user asked on 2026-11-27 for Phase 1 to be worked through without
questions; `PLAN.md` has the batch). **Phase 1 is done** (M99–M117, ended by M117's coverage check, D-119). This is the long-range map, not a milestone list: `PLAN.md` stays the order of work,
and each item here still becomes a `PLAN.md` milestone with rules and acceptance criteria, agreed before it starts
(`CLAUDE.md`, "Working style"). Sizes are rough guesses in milestones, to show proportion, not promises.

## The goal

Two players (human or bot, either side) play a complete, legal game of Warhammer 40,000 11th edition:

- with **any army** that can be mustered under 25 Muster Armies, at Incursion or Strike Force;
- on **any of the 45 published layouts**, with **any of the 25 primary missions** and the **18 secondary missions**;
- with every rule the armies on the table use either implemented or, where it is not yet, refused with a rule-cited
  reason (the D-026 / D-071 principle, kept to the end: nothing is ever silently ignored);
- and with a **bot that plays whichever mission it is given**, without mission-specific code.

"Any army" is defined as: every standard, currently legal datasheet, detachment, enhancement and stratagem in the
pinned data version. Legends, Crusade and the like are out for now (the user, 2026-11-20).

## Where the project stands

| Area | Today | Gap to the goal |
|---|---|---|
| Core rules 01–14 | The turn sequence, the attack sequence, moves, charges, fights, 2D terrain, objectives; 10.07 Indirect Shooting since M101 | The z axis (13.06, 13.11, 22.05); every rule number has tests or a decision (M117, D-119) |
| Core rules 15–23 | 15.01, 15.02, 15.04 (M95), 15.08, 15.09, 15.11, 15.12 (M96), 15.05, 15.06 (M97), 15.07 (M110), 15.03, 15.10 (M112: every core stratagem), 17.01 and 17.03 | auras, psychic; done since: actions (M108), attached units (M107), reserves with 15.07 Rapid Ingress (M110), transports with Firing Deck (M111), flying and surging in 2D with Hover (M113; the surge triggers as data, the factions' own in Phase 3), aircraft (M114; Plunging Fire with the z axis), FRAME and Super-Heavy Walker (M115; hull footprints as data) |
| Core abilities (24) | All 21 weapon abilities and random A/D (M99: Anti, Devastating Wounds, Melta, Lance; M100: Lethal Hits, Psychic, Cleave, One Shot; M101: Indirect Fire, Precision; M102: a random X, random A in melee, 24.23's choice) | None in the core: the unit core abilities are applied (M104–M115, the app's Damaged in M117); see Phase 1 |
| Missions | The house mission (D-084) and the mission pack (M118–M134): 25 primaries, 18 secondaries, force dispositions, the matrix, 45 layouts, as data | Faction secondaries and rules that read missions (Phase 4) |
| Armies | 11 datasheets, 2 factions in custom battles, Incursion only | About 28 faction lists, 256 detachments, well over a thousand datasheets |
| Unit, faction and detachment rules | Loaded and shown as text; since M146 (D-148) a rule with a record is applied (all of the stock lists' rules since M151, D-153; 39 of the 43 since M150: Synapse, Onslaught, Guardian Organism, Stabilisation Talons, Veterans of the Long War, Vanguard Predator, Dark Pacts, Shadow in the Warp, Focus of Hatred, Empyric Wellspring, Chance for Glory, Despoilers, Death Scream, Resilient Organism, Skulking Horrors, Lord of Chaos, Will of the Hive Mind, twelve stratagems and ten enhancements; re-rolls and roll changes since M147, D-149; triggered effects since M148, D-150; faction stratagems since M149, D-151; moves out of sequence, eligibility and redeploying since M150, D-152) | The largest part of the whole roadmap: Phase 4 |
| Bot | Plays the house mission and, through a read-only scoring forecast, the mission pack's cards (M134), uses cover, works as an army; Command Re-roll and Insane Bravery behind keys (M95); Fire Overwatch, Heroic Intervention and Counteroffensive behind keys (M96); Explosives and Crushing Impact behind keys (M97), Crushing Impact priced in its charge planning (M98) | Mission-generic scoring, actions, Epic Challenge and Smokescreen (M112, behind keys, off), when to arrive from reserves (M110 brings them in at once; placing them and Rapid Ingress behind keys, off), riding in transports (M111 disembarks at once and never embarks; `ride` behind a key, off) and Firing Deck, taking to the skies without Hover and surge moves (M113, behind keys, off), abilities |
| Client | Hotseat, bot, army builder, hand deployment | A screen for every new decision, a mission and layout picker, the full army builder |

Sources of rules text, and their limits:

- `docs/rules/`: the PDF core rules. Source of truth.
- `docs/gdmissions/`: the same rules plus 101 app-only entries, the mission pack, layouts (images) and detachment
  names with costs. Third-party and unverified.
- BSData (`tools/fetch_bsdata.py`): datasheets and list-building data. Whether it carries detachment rules,
  stratagems and enhancements for 11th edition could not be checked from the cloud session (question 4 below).
- `docs/wahapedia/` (`tools/fetch_wahapedia.py`, 2026-11-28): Wahapedia's 11th edition data export. It holds the text of
  faction rules, detachment rules, enhancements and stratagems, with datasheets, points, keywords and Leader pairings
  (`docs/wahapedia/00_index.md`). Third-party and unverified; it has the stratagems BSData lacks (question 4).

## The order, and why

```
Phase 0  decisions and groundwork
Phase 1  finish the core rules           -- nothing below works without these (done: M99-M117)
Phase 2  the mission system              -- can start alongside Phase 1 once actions (16) exist
Phase 3  mustering any army              -- data and list building; needs attached units (19) from Phase 1
Phase 4  army rules as data              -- needs Phases 1 and 3; by far the longest
Phase 5  the bot                         -- one slice at the end of each phase above, not a phase at the end
Phase 6  the client                      -- likewise, one slice per engine feature
Phase 7  proving it and keeping it true
```

Phases 5 and 6 are written as their own sections so their design is in one place, but the work is done feature by
feature: an engine milestone, then its client and bot milestones, as M86 / M87 and M88 / M89 were.

## Phase 0: decisions and groundwork (2–3 milestones)

1. **Audit the app-only rules.** *Done in M92 (D-093): the scraped app text overrides the supplied wording.* Compare the 101 *APP* entries in `docs/gdmissions/core_rules/` with the working
   assumptions in D-009, D-010, D-011, D-012, D-015 and D-069. Record each difference as a decision; fix the engine
   where the user agrees the scraped wording is right. This also settles which remaining "known gaps" are closed.
2. **Engine-paced dice rolls.** *Done in M94 (D-095): every roll is a RollDice decision of its roller's; the game
   session paces it (a human presses Roll with the dice pop-ups on), replays and saves record it (format 2), and
   apply_action still makes it inline. A random D is rolled once per batch, and no roll has a window after it yet: the
   per-attack damage split and the windows are for Command Re-roll and Feel No Pain.* Every roll becomes a point the engine
   can stop at. Command Re-roll, re-roll abilities, Feel No Pain, Fire Overwatch and most reactive stratagems need a
   decision between a roll and its result, so this comes before Phase 1's stratagems. Every replay is regenerated.
3. **Reaction windows.** *Done in M95 (D-096): a window is a UseStratagems decision for the side that can use a
   stratagem there, ordered by Rules Sequencing; its first timings are "just after a roll" (Command Re-roll) and "just
   before a battle-shock roll" (Insane Bravery), with CP spent (15.01) and a random D rolled per attack. Later timings
   (the end of a phase, after a unit's attacks) add to the same mechanism.* A general way for the opposing side to be
   offered a decision at a trigger ("just after an enemy unit ends a move", "just after a unit is selected to fight").
   Built once, used by stratagems, abilities and mission rules. Rules Sequencing (app-only) decides the order when both
   sides have one.
4. **Settle the open questions** at the end of this file; question 4 changes the size of Phase 4.

## Phase 1: finish the core rules (about 25–35 milestones) ✅ (done: M99–M117)

Each line is roughly one engine milestone, with its client and bot slices to follow. The order inside the phase is by
what unlocks the most datasheets.

**Weapon abilities (24)**: Lethal Hits, Devastating Wounds, Anti, Melta, Lance, Precision, Cleave,
Close-Quarters, Indirect Fire with 10.07, One Shot, Psychic, random A on melee weapons. After this no weapon profile
is refused. *M99 (D-101) did Anti, Devastating Wounds, Melta and Lance; Close-Quarters has been in since M8 (24.07,
with [PISTOL]). M100 (D-102) did Lethal Hits, Psychic, Cleave, One Shot and the keyword-conditioned forms (24.01).
M101 (D-103) did Indirect Fire with 10.07 and Precision, so every weapon ability of section 24 is implemented. M102
(D-104) did a random X, random A on melee weapons and the choice of 24.23 with [DEVASTATING WOUNDS]: no profile is
refused for a core ability now.*

**Unit core abilities (24)**: Feel No Pain, Deadly Demise, Fights First, Stealth, Lone Operative, Scouts and the
Scout move, Infiltrators, Deep Strike, Leader, Support, Firing Deck, Hover, Super-Heavy Walker. Duplicated
Abilities (24.02) applies throughout. *M103 (D-105) made them data: the fetch tool reads their X from BSData's name
modifiers and evaluates hidden-ability conditions, and core types each one from its name, with 24.02's instances and
Scouts' rule as queries. M104 (D-106) applies Feel No Pain and Deadly Demise, M105 (D-107) Stealth, Lone Operative
and Fights First, M106 (D-108) Scouts with its scout move in a Resolve Pre-battle Abilities step after deployment, and
Infiltrators, M107 (D-109) Leader and Support: attached units (19) formed in the army list or the scenario and played
as one unit, keywords and core abilities per model, M110 (D-112) Deep Strike with strategic reserves (20), M111 (D-113)
Firing Deck with transports (18), M113 (D-115) Hover, M115 (D-117) Super-Heavy Walker: every unit core ability of the PDF's section 24 is applied, and M117 (D-119) applied the app's Damaged (24.39).*

**Rule sections**

| Section | What it adds | Depends on |
|---|---|---|
| 15 Stratagems | CP spending, 15.01, the eleven core stratagems (M95: 15.01, Command Re-roll, Insane Bravery; M96: Fire Overwatch with Snap Shooting, Heroic Intervention, Counteroffensive; M97: Explosives, Crushing Impact; M110: Rapid Ingress); faction stratagems as records with app 15.01.01-15.01.03 since M149 (D-151) | Phase 0 items 2 and 3 |
| 16 Actions | Starting, completing and interrupting actions (M108, D-110: done, with test-only actions) | none; Phase 2 needs it |
| 17.02 FRAME | Models measured to a frame, not a base (done in M115, D-117: hull footprints from the fetch tool's table, as ovals; a rectangle and a FRAME model's overhang open) | the fetch tool's "Hull" bases |
| 19 Attached Units | Leaders and Support joined to bodyguards; 19.02 allocation, Precision | Leader, Support |
| 18 Transports | Capacity, embarking, the disembark moves, destroyed transports (M111, D-113: done with stand-in data; the fetch tool doesn't read BSData's Transport text yet) | Firing Deck uses it |
| 20 Strategic Reserves | Reserves, arriving, the ingress move; Deep Strike and Rapid Ingress (M110, D-112: done; repositioned units since M114's aircraft, D-116) | reaction windows |
| 21 Flying and Surging | Surge moves; flying over models and terrain (done in 2D in M113, D-115) | partly the z axis |
| 22 Other rules | Auras, faction abilities, psychic and wargear abilities, Plunging Fire (22.01, 22.02, 22.04 and 22.05's TOWERING clause done in M146, D-148) | 22.03 done in M148 (D-150); 22.05's height clause with the z axis |
| 23 Aircraft | Aircraft deployment, movement, shooting, fighting (done in M114, D-116; 23.03 with 22.05's TOWERING clause in M146, D-148) | reserves, Hover |
| 14.03 | Securing objectives (M109, D-111: done, with test-only rules; the factions' rules wait for Phase 3) | none |

**The z axis stays out.** 13.06 Moving Vertically, 13.11 gaps above 3", 22.05 Plunging Fire and the height part of
21.03 need height. The engine is 2D by decision (D-087), and the user confirmed 2D is fine for now (2026-11-20), so
these stay `TODO(z)` and are not part of this roadmap. Any ability that only matters with height is recorded as
"not modelled" in the coverage table instead of being refused.

**Battle size.** Strike Force (2,000 points) beside Incursion: unit limits, DP and enhancement limits from 25.03, and
the bot's time budgets re-measured at twice the army. *Done in M116 (D-118): a list's battle size, its points total and
unit limits, stock Strike Force lists, the builder, random armies and the arena at either size, and the bot's decision
times at 2,000 points; DP and enhancements wait for detachments (Phase 3).*

Done when: every one of the 156 rule numbers has tests or a recorded decision saying why it has none (the z-axis
rules among the latter), and every core ability is implemented. *Done in M117 (D-119): a test (`D119_Coverage`) checks
that every rule number of `docs/rules/00_index.md` has tests named after it or an exemption; the exemptions are 22.01-22.04
(datasheet abilities: Phase 4's effect layer) and 22.05 Plunging Fire with 23.03 (out with the z axis, answer 1 below;
its TOWERING clause would work in 2D, noted for the user); 24 rule numbers tested only under other names got their own
tests, and the app's 24.39 Damaged was applied. Phase 1 is done. Since M146 (D-148) only 22.03 is exempt: 22.01,
22.02 and 22.04 are applied by records, and 22.05's TOWERING clause with 23.03 by the engine; since M148 (D-150) none
is: a record's psychic mortal wounds are 22.03's psychic attacks.*

## Phase 2: the mission system (about 10–14 milestones; planned as M118–M134) ✅ (done: M118–M134)

*Planned with the user on 2026-12-03: `PLAN.md` has the batch (M118–M134), worked through like Phase 1, with the
user's answers (answers 7-12 below). Items 1-9 map onto it; the terrain editor (Phase 6) comes before the layouts, and
the batch ends with its client and bot slices.*

The aim is that a mission is **data**, read by one scoring engine, so that the 25 primaries and 18 secondaries are
files and not code, and so that the bot can read the same data (Phase 5).

1. **Battlefield roles.** *Done in M118 (D-120): six deployment maps with zones of any shape, the Attacker and the
   Defender, territories, No Man's Land, table quarters, the centre, typed objectives, mission files
   (`house_d084.json`).* Attacker and Defender, battlefield edges, deployment zones, territory, no man's land;
   objectives typed as home, central and expansion; terrain areas that are objectives. Replaces D-084's fixed areas
   (the house mission stays as one more mission file, so its replays keep working).
2. **Mission state.** *Done in M119 (D-121): tags on objectives, terrain areas and units with an owner and a
   lifetime, operation markers attached to an objective or a terrain area, and the turn history (destroyed this turn and
   the previous one, by whom and where, left the battlefield, control and places at the start of the turn, actions
   completed), kept by a mission with `"mission_state": true`.* Named markers and tags that cards create and read, kept generic: operation markers, and
   objectives or terrain areas marked as cleansed, consecrated, trapped, triangulated, surveilled, decoyed and so
   on. One mechanism (a tag on a unit, objective, terrain area or point, with an owner and a lifetime), not one field
   per card.
3. **Mission actions.** *Done in M120 (D-122): the twelve cards' actions as data on 16.01's action card (a subject
   selected at the start, its conditions, completion conditions, the restriction, effects that add a tag or place or
   remove an operation marker).* The cards' actions (Cleanse, Booby Trap, Sensor Sweep, ...) as data on top of 16 Actions:
   starts, units, use limit, completes, effect, restriction.
4. **The scoring language.** *Done in M121 (D-123): a card is blocks of rows (rounds, a trigger, a count from a fixed
   vocabulary with filters and a test, VP, `or` / `cumulative` / "up to", the caps per card and source), scored where
   07.02, 07.03 and 08.05 put mission rules; D-084 is a card per side, scoring as before.* A small declarative format for a scoring rule: when it is checked (any battle round,
   second battle round onwards, end of battle), the trigger (end of your turn, end of your Command phase, ...), the
   condition, the VP, and how rows combine (alternative, cumulative, per unit, per event, capped). The site's card
   data already has this shape (`docs/gdmissions/missions/`), which is the evidence that it fits all 43 cards. The
   conditions need a fixed vocabulary of queries the engine answers: units destroyed this turn, control of an
   objective, units wholly within a zone, a tag present, starting strength, and the like.
   *M122 (D-124) added the cards' rules beyond scoring: selections at the start of the battle, the start and the end of
   your turn, and "each time" triggers, as data making tags and operation markers.*
5. **Primary missions.** *M123 (D-125): a card is a data file (`data/missions/primaries/`); Take and Hold and Purge
   the Foe are in. M124 (D-126): Reconnaissance and Priority Assets, with their actions. M125 (D-127): Disruption;
   all five decks are in.* The five decks, transcribed into that format, each with tests named after its card.
6. **Force disposition and the matrix.** Each player's disposition, taken from their detachments, picks their
   primary mission. The two players usually score different primaries, so missions are per side. *M126 (D-128): a
   mission-pack scenario names each side's disposition (free for now) and the matrix (`data/missions/matrix.json`)
   gives each side's primary.*
7. **Secondary missions.** Fixed or Tactical, chosen secretly; the Tactical deck, drawing, "when drawn" rules,
   discarding, and the VP caps from the Tournament Companion. *M127 (D-129): the engine, on a deck of test cards: step 6
   (secret, then revealed), each draw a roll, WHEN DRAWN, the 1CP swap, achieving and discarding at the end of each turn
   as decisions, the caps. M128 (D-130): the 18 cards, the mission pack's deck, each row tested.*
8. **The game sequence** from the Tournament Companion: muster, determine mission, determine layout, create the
   battlefield, attacker and defender, secondaries, deployment, first turn, and the end-of-battle result. *M126
   (D-128): all but the secondaries (M127): the layout file, the roll-offs for the Attacker and the first turn, the
   Defender deploying first with the TITANIC skip, five rounds played out, most VP wins and equal VP a draw. M127
   (D-129): step 6.*
9. **Layouts.** Transcribe the 45 measured layout images into scenario terrain files. This is hand work checked by
   eye: render each file in the client and compare it with the image. A terrain editor (already listed under
   "Later", item 1) makes this much faster and should come first. *M129 (D-131): the terrain editor first
   (`--layout-editor`, over a layout image), and before it terrain objectives of any convex shape, since each layout's
   objectives are baseplates (14.01). M130 (D-132): the Take and Hold matchups' 15 layouts. M131 (D-133): the next 15. M132 (D-134): the last 15, all 45 in.*
10. **Playing it.** The client and the bot for all of the above. *M133 (D-135): the client for missions: a custom battle on the mission pack (any pairing of dispositions, any of
   its three layouts), the Mission panel with each card's VP per battle round, the cards in words, the secondary
   choice and card-rule pickers, operation markers and tags on the board. M134 (D-136): the bot for missions: a
   read-only scoring forecast (the VP each objective is worth from the cards in play), read by its objective terms,
   army plan and shooting in a mission-pack game, and the arena over the matrix.*

Done when: any pairing of dispositions on any of its three layouts can be set up and scored to the end, and each
card's scoring is covered by tests with scripted games. *Done in M134 (D-136): every pairing builds and starts on
each of its three layouts (`M133_CustomPack`), the arena's matrix run plays all 75 to the end of battle round 5, and
every row of the 25 primary and 18 secondary cards is tested in scripted games (`MC_<Card>_*`). Phase 2 is done.*

## Phase 3: mustering any army (about 8–12 milestones; planned as M135–M143)

*Planned with the user on 2026-12-06: `PLAN.md` has the batch (M135–M143), worked through like Phases 1 and 2, with
the user's answers (answers 14-19 below). Items 1-5 map onto it in order: M135-M136 (item 1), M137-M138 (item 2), M139
(item 3), M140-M142 (item 4, with the bot's slice), M143 (item 5). BSData's repositories were removed on 2026-11-12, so
the pinned commit's catalogues are committed in `data/bsdata/` and every milestone runs in the cloud, with no
hand-offs.*

1. **Bulk datasheets.** Run the fetch tool over whole BSData catalogues instead of one unit at a time, with a
   coverage report: datasheets converted, datasheets refused and why. Finish the fetch tool's known gaps (the
   "Hunter" profiles, wargear limits, `modifiers` and `hidden`, bases with no size, mixed ranged/melee profiles).
   `data/units/` grows from 11 files to all of them, so its layout becomes one folder per faction.
2. **The rest of the roster data.** Detachments with their force dispositions and DP (cross-checked against
   `docs/gdmissions/detachments.md`), enhancements with points, Leader and Support attachment lists, transport
   capacities, Warlord rules, allied units.
3. **Muster Armies (25).** Army faction, battle size, DP, detachment restrictions, unit limits (Battleline and
   Dedicated Transport doubled, Epic Hero 1), Warlord, attaching Leaders and Support, enhancements. All as
   validation with rule-cited reasons, like the rest of the engine.
4. **The army builder** for every faction, and **importing a roster** from a New Recruit export so a player can
   bring a list they already have.
5. **Updating the data.** A repeatable way to move the pinned BSData commit forward: regenerate, diff, list what
   changed (the site's faction changelog in `docs/gdmissions/changelog/` shows how often this happens: 15 data
   versions in five months). BSData's repositories are gone (2026-11-12), so M143 swaps in a new catalogue set when a
   source appears, and reports drift against Wahapedia's export meanwhile.

Done when: every faction's catalogue converts with a coverage report, and a legal 2,000-point list of any faction
can be built, saved, loaded and deployed. *Done in M143 (D-145): every catalogue converts with the coverage report
(M135-M136: 968 of 1,086 datasheets load, each other one a data absence the report names); a legal Strike Force roster
of every musterable faction is built, saved, loaded, deployed and played to the end by M142's soak with its follow-up
(34 of 34 factions, 102 of 102 games on the house mission and 102 of 102 on the pack; the two Titanicus catalogues have
no detachment). Item 5 is `tools/fetch_bsdata.py --swap` (a new catalogue set in, frozen copies at the old pin for older
files, the change list) and the drift report against Wahapedia's latest export (`--drift`); no real swap yet, for want
of a catalogue source. Phase 3 is done. Left for Phase 4: every detachment rule, enhancement effect, datasheet and
faction ability and stratagem (shown as text and flagged on the lists), the three datasheets with an unreadable Feel No
Pain, the 118 datasheets that don't load (hull footprints, model types without a profile), and the factions' order
(question 5).*

## Phase 4: army rules as data (open-ended; the bulk of the project)

*Planned with the user on 2026-12-08: `PLAN.md` has batch 4.1 (M145–M155), worked through like Phases 1–3, with the
user's answers (answers 22–25 below). It builds the effect layer through the stock lists' own rules. Items 1–3 started
in M145 (done, D-147: the design, one modifier pipeline, the rules inventory with the coverage report
`docs/dev/coverage/army_rules.md` and the pre-game notice); M146 (done, D-148) built item 1's record kernel and its
passive blocks, with the stock lists' first seven records; M147 (done, D-149) its re-rolls and roll changes (mandatory
and optional, once-per limits), with four more; M148 (done, D-150) its triggered effects (triggers in 01.03.02's
order, tests, mortal wounds, selections and persisting effects with one lifetime mechanism, CP), with eleven more;
M149 (done, D-151) faction stratagems as data (the `Stratagem` id, a record's CP, WHEN and TARGET, 15.01's limits,
app 15.01.01's cost changes, healing and returning models), with eleven more (33 of the 43); M150 (done, D-152)
moves out of sequence and eligibility (`ends_move`, a rule's Normal move, app 09.05.01 and 07.02.01, Overrun's
consolidation, eligibility after falling back, Fights First granted, redeploying after deployment), with six more (39
of the 43; Black Crusade moved to M151); M151 (done, D-153) the long tail (hand-written rules behind the record
interface, app 05.03.02's attack pools, app 05.04.05's fight on death, grants for some targets), so every rule of the
four stock lists is applied (the last four: Hyper Adaptations, Predatory Imperative, Death Frenzy, Black Crusade, and
the Tyrannofex's Damaged); M152 (done, D-154) Phase 3's muster leftovers (the allies rules typed from Wahapedia,
BSData's 101 unknown limits read as caps on the army's units, the 116 bearers corrected);
item 1's blocks are M146–M150, item 5 is M151, and item 4 begins with the stock lists. The client is M153 (done,
D-155) and the bot M154 (done, D-156: its odds read the records, and one chooser simulates every optional use, faction
stratagem, cost change and rule choice). M155 (done, D-157) reviewed the batch
(`docs/dev/reviews/2026-12-10_phase4_batch41_review.md`): a sentence-form reader would draft about one rule in seven
whole, so records stay hand-written and the reader is kept as triage (`tools/measure_sentence_forms.py`); it proposes
batch 4.2 (the rest of Chaos Space Marines and Tyranids, block first), planned with the user on 2026-12-14. Batch 4.2
(M157-M169, D-163-D-176) applied every rule of the two catalogues, their allied units' included, but Crucible content
and 15 rules not in play in a Chaos Space Marines army; M170 (done, D-177) reviewed it
(`docs/dev/reviews/2026-12-20_phase4_batch42_review.md`) and proposed batch 4.3, Space Marines with the chapters
(M171-M183), planned from the coordinator's rulings. Batch 4.3 (reviewed by M183, D-209) and batch 4.5, Astra Militarum
(M200-M213, reviewed by M212, D-242, `docs/dev/reviews/2026-12-28_phase4_batch45_review.md`), are done; batches 4.4
(Necrons) and 4.6 (the Knights) are planned, in part done, and paused (2026-12-28).*

Datasheet abilities, faction rules, detachment rules, enhancements and stratagems. There are thousands of them, so
they cannot be hand-written one function each. The plan is an **effect layer**: a rule is a data record made of a
few building blocks the engine implements once. (The user left the choice between this and plain code per rule to
Claude, 2026-11-20. The effect layer is chosen because the volume is in the thousands, because data records can be
counted for the coverage table, and because the bot's simulator then sees every ability through the same few blocks.
Rules that do not fit still get hand-written code: item 5.)

1. **The building blocks.** Worked out from a survey of real abilities, not guessed; expected to include:
   - *when it applies:* always, while leading, in a phase, in an aura (22.01), once per battle or turn, when a
     trigger fires (a reaction window from Phase 0);
   - *who it applies to:* this model, this unit, friendly units with a keyword in range, the target, the attacker;
   - *what it does:* modify a characteristic or a roll (through D-011's caps), grant a core or weapon ability,
     allow a re-roll, deal mortal wounds, let a unit move, shoot or fight out of sequence, change eligibility
     (advance and charge, fall back and shoot), return models, change set-up, change CP or VP.
2. **The refusal rule, extended.** A datasheet with an ability that has no record is playable only with that
   ability shown as "not implemented" and both players told so before the game; a roster's coverage is shown in the
   builder. This keeps every intermediate version honest.
3. **Coverage, tracked.** A generated table: per faction, how many abilities, detachment rules, enhancements and
   stratagems have records. It is the progress bar for the whole phase.
4. **One faction at a time.** Chaos Space Marines and Tyranids first, because their datasheets and rosters are
   already here, then by the user's order (answer 22: Space Marines with the chapters, Necrons, Astra Militarum, the
   Knights). A faction is done when its datasheets, army rule, detachments, enhancements and stratagems are all
   covered and a bot-against-bot game with each detachment runs to the end.
5. **The long tail.** Some rules will not fit the building blocks. Each gets either a new block (if others will use
   it) or a small hand-written rule with its own tests. Expect this to be a real share of the work.

The blocking question was the **text**: BSData has faction rules, detachment rules and enhancements, but not the
stratagems (question 4). Since 2026-11-28 those are in `docs/wahapedia/`, a third-party transcription to check
against the app.

## Phase 5: the bot

The bot is already a player that only submits actions and judges positions with its own simulator (D-054), so every
engine feature reaches it as new legal actions. What has to change is how it values a position.

1. **Mission-generic scoring.** Today's objective terms (D-086) are written for the house mission. Replace them
   with one term: the VP each side can expect from the mission data in play. The engine exposes the scoring rules
   as a read-only query ("what does this side score if the turn ends like this", "which conditions are still open");
   the bot values moves by expected VP swing. With missions as data (Phase 2), a new mission needs no bot code.
   This is what makes the bot adapt to all the mission types. *M134 (D-136), a first step: the read-only forecast
   (`core/rules/scoring_forecast.hpp`: the VP the active cards would score at the scorings after a turn, and each
   objective's worth to a side), read by D-086's objective terms in place of the house mission's VP in a
   mission-pack game; the terms themselves (reach, the enemy's distributions) are still D-086's.*
2. **The asymmetry.** The two sides score different primaries, so the bot values its own scoring and denies its
   opponent's, each read from that side's card.
3. **Mission actions.** Starting an action costs shooting or more; the bot weighs the VP against what the unit
   would otherwise do.
4. **Secondaries.** Choosing Fixed or Tactical before the game; with Tactical, which cards to keep, play for or
   discard.
5. **Stratagems and CP.** When to spend, and what to keep back for a reaction. Reactions need the simulator to
   model the opponent's possible replies, which it does not do today.
6. **Reserves, transports, leaders, abilities.** Arrival turns and spots; embark and disembark plans; keeping
   leaders alive; using once-per-battle abilities at a good time. Abilities reach the simulator through the effect
   layer, so the bot sees their results without being told about each one.
7. **Measured across the pack.** The arena runs the mission matrix: all 25 primaries, a spread of layouts and a
   spread of armies. A change must not make the bot worse on any mission family while improving another; the
   "identity set" (`docs/dev/bot_arena.md`) grows to cover them. *M134 (D-136): the arena's `--matrix 1` (75 games:
   every pairing on each of its layouts) and `--mission-pack`; the stock lists only, so far.*
8. **Time.** 2,000 points with reserves and reactions is far more to search than today's 1,000; budgets and the
   p95 time per decision are re-measured at each step.

The user's playtest of 2026-12-12 (`docs/playtest_feedback.md` item 6) found units still holding back off the
objectives and not trying to kill, as `docs/botfeedback.md` item 1 did at M70: item 1 here is the fix.

Done when: on every primary mission the bot beats a baseline that ignores the mission, and loses no mission family
badly to itself with sides swapped.

## Phase 6: the client

One slice per engine feature, each through `GameSession::submit` as now:

- a mission, disposition and layout picker; the cards in play shown on the board, with a VP tracker per card;
- secondary missions: choosing, the hand, drawing and discarding;
- stratagems: a prompt at each reaction window that can be answered or passed quickly, with CP shown;
- actions, reserves and arrivals, embarking and disembarking, attaching leaders, transports' passengers;
- ability effects made visible: which modifiers apply to a roll and why, auras drawn on the board;
- the army builder for every faction and battle size, roster import, and a coverage warning per list;
- the terrain editor (Phase 2 needs it early). *Done early in M129 (D-131).*

- the user's playtest notes of 2026-12-12 (`docs/playtest_feedback.md`): waiting on the opponent's dice (on by
  default), the secondary draw shown as a draw, clearer mission and card texts, Fire Overwatch's targets on the board,
  lines from shooter to target, and each weapon's expected outcome against each target.
- a "Fast" play mode (Joe's idea of 2026-12-22; not planned yet): Standard stays the default and plays like the
  tabletop game, with every roll shown on its dice card; Fast plays more like a video game, hiding the rolls and showing
  only their results (hits, wounds, models lost). "Show dice pop-ups" and "Wait for me on the bot's dice" already cover
  part of it; Fast would gather them, and the rest of the step-by-step prompts, into one choice.

Mouse-only flows still need the user's manual pass on Windows after each.

## Phase 7: proving it and keeping it true

- A replay per mission card and per rule section, as now.
- Bot-against-bot soak games across factions and missions, run in the arena, checking only that every game ends
  legally: the cheapest way to find rules that break each other.
- A full game by mouse on Windows for each new kind of decision.
- Data updates as a routine (Phase 3 item 5, M143: `--swap` and `--drift`), with the coverage table re-generated.

## Decisions and open questions

Answered by the user on 2026-11-20:

1. **The z axis:** 2D is fine for now. Vertical movement, gaps above 3" and Plunging Fire stay out (Phase 1).
2. **How army rules are written:** left to Claude; the effect layer (Phase 4).
3. **What "any army" leaves out:** Legends and similar content; standard legal units only for now.

4. **Where the army rules text comes from.** Answered on 2026-11-25 (M95), from the fetch tool's cache of the pinned
   commit (`data/bsdata/catalogues/`, gitignored, downloaded in M59 to `data/.cache/bsdata/<sha>/` and moved on 2026-12-06; `data/bsdata/source.json` names the commit). BSData's
   repository itself can't be reached from a cloud session: the session's GitHub access only reaches the user's own
   repositories, so adding BSData was refused and the git proxy refuses an anonymous read. At that commit:
   - **army rules** are there, as shared rules: Chaos Space Marines' Dark Pacts; the Tyranids' Synapse, Shadow in
     the Warp, Synaptic Web and Insidious Ambushers;
   - **detachments** are there with their rule text: 17 for Chaos Space Marines and 14 for the Tyranids (the
     Tyranid library also holds 12 Genestealer Cults detachments);
   - **enhancements** are there with their text and points: 62 for Chaos Space Marines (the Tyranid ones are linked
     another way and were not counted);
   - **stratagems are not**: no text in the stratagem form (WHEN, TARGET, EFFECT) is in any catalogue or in the
     game-system file `Warhammer 40,000.json`.

   So Phase 4 can read datasheet abilities, army rules, detachment rules and enhancements from BSData with the fetch
   tool. Each detachment's stratagems have to come from the app or the codexes, supplied by the user. The core
   stratagems are in `docs/rules/` (section 15).
   Since 2026-11-28 the stratagems are in `docs/wahapedia/`: Wahapedia's data export has every faction's 1452
   stratagems (WHEN, TARGET, EFFECT, CP, detachment), along with the other texts above, to cross-check BSData.

Answered by the user on 2026-12-03, while planning Phase 2 (`PLAN.md`, "Phase 2 of the roadmap"):

7. **Territory and No Man's Land** (used by the cards, defined nowhere in `docs/`): working assumptions, as own
   decisions: a player's territory is their side of the layout's dashed line; No Man's Land is outside both zones.
8. **How Phase 2 runs:** as a batch like Phase 1, with open rules decided by Claude and marked "own decision".
9. **Event rules for mission-pack games:** five rounds played out even after a wipe-out; force dispositions chosen
   freely until Phase 3; equal VP is a draw; no Battle Ready VP.
10. **Layouts:** a terrain editor first, then the 45 layouts over their images.
11. **Secret secondary choices:** revealed together; hidden by the client, never read by the bot; no stored deck order.
12. **Scope:** Phase 2 ends with a client and a bot slice, so a mission-pack game can be played against the bot.

Answered by the user on 2026-12-06, while planning Phase 3 (`PLAN.md`, "Phase 3 of the roadmap"):

14. **Where BSData comes from:** cloud sessions can't read it (`add_repo` refused), so the user runs the fetch tool on
    Windows at each of the batch's hand-offs and pushes its output. *Superseded the same day: the user committed the
    catalogues to `data/bsdata/` (from a mirror, `data/bsdata/source.json`), so there are no hand-offs.*
15. **Which factions:** all of them at once; Phase 4's order (question 5) stays open. *Answered on 2026-12-08
    (answer 22).*
16. **Datasheets the engine can't play yet:** every converted datasheet is committed; one that doesn't load is listed
    in the coverage report and greyed out in the builder with its reason; one that loads can be mustered, with its
    refused weapons and unimplemented abilities shown on the list.
17. **Roster import:** a structured New Recruit export (its JSON, or a BattleScribe `.ros`/`.rosz`), matched by BSData
    ids; the user adds samples to `docs/datasheets/` before M141.
18. **Hull footprints:** Claude researches published dimensions for the "Hull" and sizeless datasheets (M136), cites a
    source for each and marks it for the user's spot-check; one without a source stays unloadable and flagged.
19. **Data updates without BSData:** a swap-in tool for a new catalogue set, with its change list, and a drift report
    against Wahapedia's latest export (M143); no real swap until a catalogue source exists.

Answered by the user on 2026-12-07, after a review of Phase 3's open questions (`docs/dev/reviews/2026-12-07_phase3_review.md`):

20. **Corrections over BSData:** a small table of per-entry corrections, each citing its source (Wahapedia's export,
    the Munitorum Field Manual), is allowed. BSData stays the source of `data/`; a correction overrides one entry with
    its evidence.
21. **Next:** a Phase 3 fix-up milestone (M144) before Phase 4 is planned. The review found that "Towering Example"
    lets the Titanicus catalogues be mustered (no detachment; a Titan as Warlord; Take and Hold), against D-140/D-144.
    Canis Rex is one starting model. The review's section 3 has the proposed scope.
    *Done in M144 (D-146).*

Answered by the user on 2026-12-08, while planning Phase 4 (`PLAN.md`, "Phase 4 of the roadmap"):

22. **Faction order** (question 5): Chaos Space Marines and Tyranids, then Space Marines with the chapters, Necrons,
    Astra Militarum, then the Knights (Imperial and Chaos). The factions after the Knights are ordered at a later
    review.
23. **How Phase 4 runs:** in batches, like Phases 1–3. Batch 4.1 (M145–M155) builds the effect layer through the stock
    lists' own rules and ends with a review that plans batch 4.2 (the rest of Chaos Space Marines and Tyranids). M145,
    the design, runs in plan mode; the milestones after it run without questions.
24. **How the records are written:** by hand for now. The review measures how many rules a sentence-form reader would
    draft, and proposes a drafting tool only if it pays off.
25. **Enhancements BSData gives no bearer** (D-146 section 8): all 116 are corrected from Wahapedia's "X only" line (a
    correction per enhancement, citing its row), in M152, and BSData's other bearers are cross-checked. Sanctified in
    Slaughter is "TERMINATOR SQUAD unit only". *Done in M152 (D-154).*

Still open:

6. **Networking** ("Later", item 6) is not on this roadmap. Is it part of "complete"?

## What this adds up to

Phases 0 to 3 are bounded: roughly 45 to 65 milestones at the size the project has been working in, and at the end
of them any army can be mustered and played on any mission with core rules only, its special rules shown and
flagged. Phase 4 is where "any army, fully" is earned, and its size depends on question 4; it should be
expected to be larger than everything before it put together.
