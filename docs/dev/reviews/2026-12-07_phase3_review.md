# Phase 3 review: the open questions, an outside opinion, and what was checked (2026-12-07)

After Phase 3 (M135–M143), Claude listed every open question and every "own decision" of the batch worth a second
look (part 5). The user put them to ChatGPT and pasted its answers back (part 4). ChatGPT's answers are a third
party's: unverified unless part 2 says a claim was checked against the repo. Its links to `/workspace/VibeHammer/...`
are paths in its own copy of this repository.

## 1. The user's answers (2026-12-07)

- **A corrections table over BSData is allowed.** It is a small table of per-entry corrections, each citing its source
  (for example Wahapedia's export or the Munitorum Field Manual). It narrows the Phase 3 planning decision "BSData is
  the only source of `data/`": BSData stays the source, and a correction overrides one entry with its evidence. It is
  the vehicle for A2 (the Captain with Jump Pack's chainsword, [SUSTAINED HITS 1]) and A7 (Prescient Flash 25 points;
  the Upgrade tags on Memento Moritoi, Augury Uplink and Hagiomnifex; the two one-per-army Upgrades).
- **Next: a Phase 3 fix-up milestone (M144) before Phase 4 is planned.** It is planned in plan mode and agreed with
  the user; its proposed scope is section 3.

## 2. What Claude checked against the repo

**Confirmed:**
- **B6, Titanicus can be mustered.** "Towering Example" is in both pinned Titanicus catalogues
  (`data/bsdata/catalogues/Imperium - Adeptus Titanicus.json`, `Chaos - Titanicus Traitoris.json`) and in
  `docs/wahapedia/Abilities.csv` (000008533). If the Army Faction is ADEPTUS TITANICUS:
  - the Select Detachment Rules step is ignored;
  - one ADEPTUS TITANICUS model is the WARLORD, without CHARACTER;
  - the army has the Take and Hold force disposition.

  D-140's and D-144's "the Titanicus catalogues can't be mustered" is therefore wrong. Their Titans are hulls; whether
  their footprints are sourced is a separate gap (D-138).
- **A1, Canis Rex is one starting model.** Wahapedia gives "1 model", 415 points, composition "1 Canis Rex"
  (000001484). Our `data/units/imperium_imperial_knights_library/canis_rex.json` has two model types, Canis Rex and
  Sir Hekhtur (min 1 each), at 415 points for 2 models, so Hekhtur starts on the board. Wahapedia's export has no
  ability for Hekhtur, so how he enters play when the Knight is destroyed is unsourced: Phase 4, not M144.
- **A2, the chainsword.** `docs/wahapedia/Datasheets_wargear.csv` gives the Captain With Jump Pack's (000000083)
  Chainsword "Sustained Hits 1".
- **B2, a substring check.** `src/core/data/muster.cpp` (`detachment_errors`) meets Devoted of Ynnead's Warlord error
  when the Warlord's datasheet name appears in the error's text. The review's fix: the two datasheets' ids.
- **B9, half of 25.04 checked.** `docs/gdmissions/core_rules/25_muster_armies.md` says: "You can only select units
  with your faction keyword and units available to your army faction." Only the catalogue's offer ("available") is
  checked today.

**Already so:**
- **B7.** Every copy of an Upgrade pays its own points: `enhancement_points` counts per unit. The 2nd and 3rd copies
  aren't counted toward the enhancement limit.

**Not checkable from the session:**
- **C3, the mirrors.** `momper14/wh40k-11e` (our pin's mirror, `data/bsdata/source.json`) is said to be 25 commits
  ahead of `0f90355`, and `richardsolomou/wh40k-11e` 39 ahead, with fixes through 2026-11-19. This session's GitHub
  access doesn't reach them; a session can request read access with `add_repo`. If true, M143's `--swap` can make the
  first real swap: a milestone of its own after M144.
- **A7, the Munitorum Field Manual v1.6 values.** They come from a third-party YAML transcription. Wahapedia agrees
  on Prescient Flash at 25.
- **A9, New Recruit's JSON export.** It agrees with D-143's assumed shape, but on an Age of Sigmar export. A real 40k
  export is still to be checked.
- **The rest of part 4's facts** (Lemartes's Feel No Pain 6+, Pactbound Zealots and transports, Dreadblades and
  Freeblades, the Primaris Psyker's Psychic Barrier) are leads for Phase 4, to check against the sources then.

## 3. M144's proposed scope (to plan with the user)

1. **Towering Example (B6).** Adeptus Titanicus, and Titanicus Traitoris's version, mustered:
   - no detachment;
   - a Titan model as Warlord;
   - Take and Hold.

   D-140/D-144's claim is corrected; the soak and random rosters include them where their datasheets load.
2. **Canis Rex (A1).** One starting model at 415 points. Hekhtur's rule waits for Phase 4.
3. **The corrections table (section 1).** Each correction is keyed to its BSData entry and cites its source, and the
   coverage report lists the corrections. Its entries are A2's chainsword and A7's values.
4. **The Ynnead Warlord check by datasheet ids (B2).**
5. **"Legality unverified" (A6).** A list with a category limit BSData marks unknown (101 at the pin) is flagged, not
   passed silently: in the builder, on import and in random rosters.
6. **25.04's faction-keyword half (B9).** A unit with the army faction keyword is selectable as well as the units the
   catalogue offers.

Later, by the review's suggestions:
- **Hull footprints (A3).** Rectangles or measured outlines instead of ovals (17.02 measures to the nearest point;
  `TODO(hull-rectangle)`).
- **The first real swap (C3).** From a mirror.
- **Phase 4's planning.** D1, D2 (faction order: Space Marines with a chapter, Necrons, Astra Militarum, then Chaos
  Knights, as a suggestion) and D3 (networking).


## 4. The answers (ChatGPT, as the user pasted them)

I'd change three things first. Count Canis Rex as one starting model, make incomplete roster checks visible, and add
the Titanicus mustering exception. I also found a real New Recruit JSON export that supports your assumed structure.
The findings below use 11th-edition sources unless marked otherwise. I could check the repository's PDF transcription
and public data snapshots, but I didn't verify wording in the live official app.

### A. Data

**A1 — Disagree · High.** Canis Rex is **one starting model at 415 points** in both 11th-edition cross-checks. The
pinned BSData entry also charges **415 points total**. It nests Sir Hekhtur as a required child model, which keeps his
profile on the roster. Model him as a contingent pilot who emergency-disembarks when the Knight is destroyed. Keep the
unit's destruction pending until Hekhtur is also destroyed, and exclude him from the Knight's starting board presence
and keywords. The app-derived export also lists Hekhtur on a **25 mm** base, while the pin gives him the Knight's oval.
[Pinned catalogue](</workspace/VibeHammer/data/bsdata/catalogues/Imperium - Imperial Knights - Library.json:188>) ·
[11th-edition app-derived export](https://github.com/game-datacards/datasources/blob/main/11th/gdc/imperialknights.json)

**A2 — Agree with strict parsing · High.** The 11th-edition **Chainsword** profile has **[SUSTAINED HITS 1]** in both
cross-checks. Keep rejecting a bare `Sustained Hits` in the generic parser. This profile has enough evidence for a
correction keyed to its catalogue entry and revision.
[Wahapedia weapon row](/workspace/VibeHammer/docs/wahapedia/Datasheets_wargear.csv:282) ·
[App-derived Space Marines data](https://github.com/game-datacards/datasources/blob/main/11th/gdc/space_marines.json)

**A3 — Unsure on dimensions · Low. Disagree with oval measurement · High.** **115 × 75 mm** is a published hobby
estimate for the Rhino. I couldn't verify the measurement or which protrusions it includes. I found no reliable,
kit-specific dimensions I could cite for the Land Raider, Predator, Leman Russ, Chimera, Repulsor, Wave Serpent or
Battlewagon. The physical measurements are kit-specific. The 11th-edition rule is §17.02, which measures to the nearest
point of a **FRAME** model. An ellipse cuts off a tank's corners and can change range, contact and clearance. I'd use a
measured top-down polygon, with a labeled rectangle as a temporary approximation for boxy hulls. Keep missing geometry
from blocking roster inspection and validation.
[Rhino estimate](https://www.danireon.com/en-us/blogs/news/what-scale-is-warhammer-40k) ·
[11th-edition §17.02](/workspace/VibeHammer/docs/rules/04_advanced_rules/17_monsters_and_vehicles.md:21)

**A4 — Agree with skipping the automatic join · High.** The 11th-edition app-derived data corroborates the detachment
associations, but the associations alone are insufficient. Veiled Blade's detachment rule **requires** the relevant
ability and points surcharge for each Assassin. Pantheon of Woe has its own bearer and compulsory-selection rules, and
Contagion Engines has eligibility conferred by the detachment. I'd encode each case from its detachment rule, including
whether the selection consumes a slot, and use the Wahapedia link as a cross-check. Until then, surface the omissions
during mustering.
[Agents](https://github.com/game-datacards/datasources/blob/main/11th/gdc/agents.json) ·
[Necrons](https://github.com/game-datacards/datasources/blob/main/11th/gdc/necrons.json) ·
[Death Guard](https://github.com/game-datacards/datasources/blob/main/11th/gdc/deathguard.json)

**A5 — Agree as a stop-gap · High.** Keep the underlying bodyguard candidates and mark each unresolved pairing as
conditional. Once roster choices are known, resolve each unit's effective Mark from its fixed keywords and selections,
then require a shared Mark in addition to the ordinary attachment rules. Evaluate the two units before attaching them
so the combined unit's keywords can't satisfy its own prerequisite. The pinned 11th-edition rule also applies the
shared-Mark check to transports and restricts which Marks some units can select.
[Pactbound Zealots catalogue rule](</workspace/VibeHammer/data/bsdata/catalogues/Chaos - Chaos Space Marines.json:6304>)

**A6 — Disagree with silent acceptance · High.** An affected roster can be playable while its legality is
**unverified**. Report the unresolved constraint and carry that status through bot generation and imports. For
11th-edition **allies**, Chaos Knights' Dreadblades allows **one Titanic Chaos Knights model or up to three War Dog
models** in an all-CHAOS army. Imperial Knights' Freeblades uses **Armigers** in the corresponding all-IMPERIUM rule.
Those allies can neither be Warlord nor receive enhancements. I didn't verify a separate War Dog share rule for a native
Knights army.
[Dreadblades](https://github.com/game-datacards/datasources/blob/main/11th/gdc/chaosknights.json) ·
[Freeblades](https://github.com/game-datacards/datasources/blob/main/11th/gdc/imperialknights.json)

**A7 — Disagree on points and tags, agree on Stormlance · High for the checked snapshot.** The snapshot of GW's
11th-edition **Munitorum Field Manual v1.6** gives **Prescient Flash 25 points**, tags **Memento Moritoi**,
**Augury Uplink** and **Hagiomnifex** as Upgrades, and gives **Stormlance Task Force 1 DP** for all three chapters
named. Memento Moritoi and Augury Uplink are each explicitly **one per army**. Keep the Upgrade flag, bearer eligibility
and copy cap as separate fields.
[Blood Angels](https://github.com/richardsolomou/wh40k-11e-mfm/blob/main/data/blood-angels.yaml) ·
[Custodes](https://github.com/richardsolomou/wh40k-11e-mfm/blob/main/data/adeptus-custodes.yaml) ·
[Sororitas](https://github.com/richardsolomou/wh40k-11e-mfm/blob/main/data/adepta-sororitas.yaml) ·
[Black Templars](https://github.com/richardsolomou/wh40k-11e-mfm/blob/main/data/black-templars.yaml) ·
[Deathwatch](https://github.com/richardsolomou/wh40k-11e-mfm/blob/main/data/deathwatch.yaml)

**A8 — Unsure · Medium.** Praetorium's 11th-edition reader traverses `importRootEntries` transitively, so your
interpretation has a precedent. The BattleScribe/New Recruit conformance material I found establishes direct imports,
but I couldn't confirm two-hop behavior in either app. I'd retain the traversal as provisional and test a minimal
A → B → C catalogue in both clients, then check whether an Agent is available and legal in a real chapter roster. Those
are separate checks.
[Praetorium traversal](https://github.com/richardsolomou/praetorium.gg/blob/main/src/core/catalogue.ts) ·
[BattleScribe/New Recruit conformance report](https://github.com/WarHub/battlescribe-spec/blob/main/docs/nr-behavioral-differences.md#import-ordering)

**A9 — Agree · High for the structure.** New Recruit's **JSON export button** converts its `.ros` XML and flattens
collection wrappers. A captured export has `roster.forces[]`, `force.selections[]`, plain attribute keys, numeric
selection counts and nested `force.forces[]`. Empty collections can be omitted. New Recruit's internal save format uses
a separate `option_id`/`options` structure. The capture is from Age of Sigmar using the same exporter. I'd still test a
real 40k export for catalogue IDs, nested selections and attachment data before advertising full compatibility.
[Captured JSON export](https://github.com/daviseford/aos-reminders/blob/master/src/tests/fixtures/aos4/import/new-recruit/lists/boc-001-all-units/list.json) ·
[Exporter analysis](https://github.com/WarHub/battlescribe-spec/blob/main/docs/nr-export-internals.md)

### B. Rules decisions

**B1 — Agree · High.** Apply the 11th-edition §25.03 defaults and then enforce explicit tighter restrictions under
§25.04. The 11th-edition data supports all three examples. Patriarch has a specific one-per-army rule, Shadowseer has a
one-per-army default with exceptions allowed, and Grimaldus is an Epic Hero.
[Core muster rules](/workspace/VibeHammer/docs/rules/05_reference/25_rules_appendix.md) ·
[Genestealer Cults](https://github.com/game-datacards/datasources/blob/main/11th/gdc/gsc.json) ·
[Asuryani](https://github.com/game-datacards/datasources/blob/main/11th/gdc/aeldari.json) ·
[Black Templars](https://github.com/game-datacards/datasources/blob/main/11th/gdc/blacktemplar.json)

**B2 — Disagree · High.** Use a typed restriction containing the two allowed datasheet IDs, and check the selected
Warlord against that set. A substring match is fragile under spelling changes, overlapping names and rewritten
diagnostics. Keep the 11th-edition restriction text for display.
[Current muster check](/workspace/VibeHammer/src/core/data/muster.cpp:164)

**B3 — Agree · High on mortal wounds.** In 11th edition, §24.10 explicitly makes Devastating Wounds inflict mortal
wounds, so a mortal-only Feel No Pain applies. Preserve damage provenance for effects restricted to psychic attacks,
and keep the one-model damage limit per Devastating critical wound. The 11th-edition app-derived data gives the
Primaris Psyker's led unit **Feel No Pain 4+ against psychic attacks** while it leads, and lists **Feel No Pain 6+**
for Lemartes. I couldn't resolve the Datasmith's pinned Feel No Pain entry.
[Core abilities](/workspace/VibeHammer/docs/rules/05_reference/24_core_abilities.md) ·
[Primaris Psyker](https://github.com/game-datacards/datasources/blob/main/11th/gdc/astramilitarum.json) ·
[Lemartes](https://github.com/game-datacards/datasources/blob/main/11th/gdc/bloodangels.json)

**B4 — Agree as a stop-gap · High.** Retain a baseline save where the text actually establishes one. Store a
conditional-only save as a pending effect and flag it in the unit's support status. The 11th-edition Primaris Psyker's
Psychic Barrier is a concrete case for testing a temporary unit-wide save.
[Astra Militarum data](https://github.com/game-datacards/datasources/blob/main/11th/gdc/astramilitarum.json)

**B5 — Agree · High.** Hunter checks the **target unit's** keywords. In 11th edition, a unit inherits keywords from its
constituent models, including a Leader while attached. A destroyed model stops contributing its keywords. Keep
model-level keyword checks for rules that specifically refer to a model.
[Mixed keywords](/workspace/VibeHammer/docs/gdmissions/core_rules/02_datasheets.md:221) ·
[FAQ Q51](/workspace/VibeHammer/docs/gdmissions/core_rules/faq.md:305)

**B6 — Disagree · High for the faction-pack exception.** The July 11th-edition faction pack's **Towering Example** lets
Adeptus Titanicus skip detachment selection and designate a Titan as Warlord without CHARACTER. It gives the army
**Take and Hold**. The pack's Titanicus Traitoris rule provides the Chaos keyword substitutions. Then apply the points
cap. The 11th-edition export has a **1,100-point Warhound**, which fits Strike Force and exceeds Incursion. The missing
geometry is a separate playability gap.
[Official Titanicus faction pack](https://assets.warhammer-community.com/eng_22-07_warhammer_40,000_faction_pack_adeptus_titanicus-pkhrobh6xn-nmtoszeaxw.pdf) ·
[Faction-pack verification](https://github.com/game-datacards/datasources/issues/89) ·
[Titan points](https://github.com/game-datacards/datasources/blob/main/11th/gdc/titan.json)

**B7 — Agree · High.** In 11th-edition §25.04 an Upgrade can go on a non-Character unit if its own bearer restrictions
allow it. Up to three copies share one army enhancement slot, and **every copy costs points**. The
one-enhancement-per-unit rule still covers attached units. Apply any explicit bearer or copy exceptions, including the
two one-per-army Upgrades in A7.
[Core muster rules](/workspace/VibeHammer/docs/rules/05_reference/25_rules_appendix.md)

**B8 — Agree · High.** Those exclusions match your stated matched-play scope. I'd keep options that a legal
matched-play selection can reveal, including allied choices hidden behind catalogue display toggles. Determine what a
hide condition means before using it as a mode exclusion.
[Catalogue conversion decisions](/workspace/VibeHammer/docs/decisions/D-138.md)

**B9 — Disagree with catalogue membership as the legality test · High.** Use a canonical army-faction ID, then check
each unit for the selected faction keyword or an explicit inclusion rule. Treat catalogue membership as availability in
the builder. Space Marine chapter choices, allied Agents, cross-faction detachment permissions and Titanicus Warlord
eligibility all exercise different parts of that model. In particular, deriving army factions solely from ordinary
CHARACTER Warlord candidates drops Titanicus before its exception can run.
[§25.02–25.04](/workspace/VibeHammer/docs/rules/05_reference/25_rules_appendix.md) ·
[Current faction derivation](/workspace/VibeHammer/src/core/data/catalogue.cpp:350)

### C. Data organisation

**C1 — Agree · High.** The grouping matches familiar player-facing categories. Keep chapters under Space Marines and
the four god-specific legions as separate Chaos factions. I'd make the groups explicit metadata so upstream filenames
can change independently of the builder.

**C2 — Agree with freezing old content · High.** Keep faction IDs stable. Let new lists use the current data revision,
and pin saves, scenarios and bot benchmarks to the revision they were created for. That preserves comparability without
holding back new Chaos Space Marines and Tyranids lists indefinitely.

**C3 — Agree with using Wahapedia as a cross-check · High.** I found two update candidates. The `momper14` mirror is
**25 commits ahead** of your pin, with a November 11 head. Richard Solomou's mirror is **39 commits ahead** and includes
post-takedown fixes through November 19. I can verify that activity, but I haven't established an ongoing maintenance
cadence. For disputed points, use the official MFM or app as the authority and keep a dated snapshot of whichever
release you ingest.
[Existing mirror comparison](https://github.com/momper14/wh40k-11e/compare/0f90355...f015101) ·
[Solomou mirror comparison](https://github.com/richardsolomou/wh40k-11e/compare/0f90355...main) ·
[Official MFM](https://mfm.warhammer-community.com/)

**C4 — Agree · High.** Keep the committed cross-check pinned for reproducible reports. Run a separately dated live
drift report against the same catalogue pin so updates can surface between swaps. Record the version or hash of each
input in both reports.

### D. Bigger questions

**D1 — Agree · High on the design, low on any percentage.** Start with typed triggers, predicates, targets, effects and
expiry, using the same action and decision pipeline as core rules. Prioritize simultaneous effects, optional reactions,
once-per scopes, delayed effects, and the difference between granting an action and granting permission to take it.
Record decisions and random outcomes through the existing replay machinery. Keep handwritten effects behind the same
interface. I'd measure the exception rate by implementing a mixed sample of datasheet abilities, faction rules and
stratagems. I don't have a defensible percentage.

**D2 — Agree with the starting pair · Medium.** Next I'd do **Space Marines plus one chapter**, then **Necrons**, then
**Astra Militarum**. Marines exercise shared datasheets and chapter restrictions. Necrons exercise restoring models and
tracking unit state. Guard exercises orders, transports and larger formations. Then use **Chaos Knights** to test a
smaller roster with substantially different movement and ally constraints. That order is based on reuse and rules
coverage. I didn't verify 11th-edition popularity rankings.

**D3 — Agree with planning for online play · High.** I'd define local matched-play completeness separately from online
support. Treat the replay action format as a starting point for the protocol. An authoritative host can validate
actions and dice, attach sequence numbers and ruleset hashes, filter player-visible state, and resume from a checkpoint
plus subsequent actions. Check determinism across platforms before depending on it for synchronization.

**D4 — Unsure on independent app wording · Medium on the audit.** The 11th-edition transcription gives concrete checks
for the implementation:

- **Dice and re-rolls.** Re-roll before modifiers, re-roll every die of a summed roll, and use the post-re-roll result
  for unmodified values. Floor modified results at 1, clamp the net hit and wound modifiers to ±1, and cap charge
  results at 12.
- **Distance and closest.** "Within" includes the boundary. "Wholly within" checks the whole base or FRAME and every
  model in a unit. The controlling player chooses among equally close candidates.
- **Targeting and Battle-shock.** Retargeting is optional when a previously eligible target becomes ineligible. Your
  decision to retarget after an earlier batch destroys a target is the interaction I'd verify first against §05.04's
  treatment of excess attacks. The one-roll rule is scoped to the Battle-shock **step** and allows explicit exceptions.
- **Random characteristics.** Roll random M once for the unit, random A per weapon before grouping identical attacks,
  and random D per damaging attack after allocation. In `D6+1`, the `+1` is part of the characteristic.

[App-derived core rules](https://gdmissions.app/11th/rules/core-rules) ·
[VibeHammer's existing audit](/workspace/VibeHammer/docs/decisions/D-093.md)

**D5 — Agree with deferring the full rerun · High.** I verified that Git with `core.autocrlf=true` produces the
expected LF bytes for the affected `.ros` fixture, and that both `.rosz` fixtures contain matching bytes. That covers
the diagnosed failure mechanism. Windows remains unverified for the fixed revision. I'd run the two affected tests on
Windows if the built binaries are still available, and use the full Windows workflow for release qualification.
[.gitattributes](/workspace/VibeHammer/.gitattributes:3) ·
[Windows workflow](/workspace/VibeHammer/.github/workflows/windows.yml)

## 5. The questions, as sent to ChatGPT

### What I'd like from you

I'm building **VibeHammer**, a C++ rules engine and 2D client for **Warhammer 40,000, 11th edition**. Most of the code
was written by an AI coding assistant working in batches. Where the rules or the data left something open, it made the
choice itself and marked it "own decision". Below are those decisions, plus the things nobody has settled yet.

For each item, please give:
1. **Verdict:** agree, disagree, or unsure.
2. **What you'd do instead**, if anything, and why.
3. **Confidence:** high, medium or low.
4. **Facts:** any facts you know that settle it (points, model counts, kit sizes). Say whether you know them for 11th
   edition or only for 10th.

**Please don't guess rules text or numbers.** If you don't know, say so; a wrong number is worse than none here.
Rule numbers like "25.03" are section numbers from the 11th edition Core Rules.

### Background, in brief

- **Data source.** Unit data comes from **BSData**, the community catalogues that BattleScribe and New Recruit use.
  - The catalogues are pinned at one commit, copied from a mirror after BSData's public repositories were taken down
    on 2026-11-12.
  - A tool converts every catalogue into the engine's JSON files.
  - BSData is the only source written into the engine's data. Wahapedia's data export and a scrape of an app's rules
    pages are used only to cross-check it.
- **Scope.** "Any army" means matched play without Legends. Legends, Crusade, Boarding Actions and Combat Patrol
  entries are left out.
- **Where the project stands.**
  - 1,086 datasheets are converted and 968 of them load.
  - Each faction catalogue (36 of them) is a faction in the army builder.
  - An army list is checked against the muster rules (25.01–25.04).
  - Rosters exported from New Recruit or BattleScribe can be imported.
  - A bot can build and play a random legal 2,000-point army for every faction that can be mustered (34 of 34).
- **What isn't implemented yet.** Unit, faction and detachment rules, enhancements' effects and faction stratagems are
  shown as text only. That is the next phase.

---

### Part A: questions about the data

**A1. Canis Rex's model count and points.** BSData's Canis Rex unit has **2 models**; Wahapedia lists **1**, so their
points don't line up. The engine uses BSData's.
*Which is right, and why might BSData model it as two?*

**A2. The Captain with Jump Pack's Astartes chainsword.** BSData gives it "Sustained Hits" with **no number**, and its
own comment says 1. The engine refuses the profile rather than guess.
*Is it [SUSTAINED HITS 1]? Is refusing until the data is fixed the right call, or should the comment be trusted?*

**A3. Hull footprints (models without a base).**
- **The gap.** Vehicles marked "Hull" in BSData (and those with no base size at all) need a footprint to be placed on
  the 2D board. Games Workshop publishes no hull dimensions.
- **What we have.** One kit has a cited size: the plastic **Rhino** hull at about **115 × 75 mm** (from a hobby blog).
  It covers 10 datasheets: Rhino, Chaos Rhino, Sororitas Rhino, Imperial Rhino, Anathema Psykana Rhino, and others
  sharing that hull.
- **What's missing.** **116 other datasheets** have no sourced size, so they don't load.

*Questions:*
- Is 115 × 75 mm right for the Rhino hull?
- Do you know reliable published dimensions for other common hulls, such as the Land Raider, Predator, Leman Russ,
  Chimera, Repulsor, Wave Serpent or Battlewagon? Please give a source for each.
- Is an oval of the hull's length and width a reasonable stand-in for measuring?

**A4. Enhancements BSData doesn't tie to a detachment.**
- **The gap.** Wahapedia lists 10 enhancements that BSData puts somewhere other than under a detachment:
  - as an option on the bearer's datasheet (the Assassins' "Veiled Blade", the C'tan's "Pantheon of Woe");
  - behind a selection made by a detachment rule (the Contagion Engines detachment's "Contagion Engine").
- **What we do.** None of BSData's conditions links these to their detachment, so the engine doesn't read them, rather
  than guess the link from Wahapedia.

*Is skipping them right, or is it safe to take the detachment link from Wahapedia?*

**A5. Pactbound Zealots and the Marks of Chaos.**
- **The rule.** This Chaos Space Marines detachment changes 21 leaders so they can join only units with the same Mark
  of Chaos.
- **Why it's hard.** Marks are chosen when mustering, and the data format can't express "same mark as the leader" yet.
- **What we do.** Under that detachment those leaders' bodyguard lists are empty and marked "unread".

*Is that a sensible stop-gap? How would you model "same mark only"?*

**A6. Category limits that depend on the rest of the army.**
- **What these are.** BSData has 315 category limits, such as allied points caps per battle size.
- **The unknown ones.** 101 of them depend on the army's other units (for example the Imperial Knights' "War Dog"
  share). These are marked "unknown" and **not checked**, so a list can break them unnoticed.

*Is not checking them acceptable for now? What's the War Dog rule in 11th edition, if you know it?*

**A7. Small differences between BSData and Wahapedia that we left as BSData has them.**
- Prescient Flash costs 20 points in BSData and 25 in Wahapedia.
- Three enhancements differ on whether they are an "Upgrade" (the Upgrade rule lets its copies share one enhancement
  slot): Memento Moritoi, Augury Uplink and Hagiomnifex.
- Stormlance Task Force: Wahapedia used to give it 2 Detachment Points for Black Templars, Blood Angels and Deathwatch,
  against 1 in BSData. Wahapedia's latest export now agrees with BSData's 1.

*Do you know the correct values?*

**A8. Does BattleScribe's `importRootEntries` carry through imports?** We assumed it does: if catalogue A imports B and
B imports C, A offers C's units. That means a Space Marine chapter offers the Agents of the Imperium through Space
Marines.
*Is that how BattleScribe and New Recruit actually behave?*

**A9. New Recruit's JSON export format.**
- **The gap.** The importer reads `.ros` and `.rosz` files (BattleScribe's XML), and New Recruit's JSON export. No real
  New Recruit JSON file was available.
- **What we assumed.** The JSON mirrors the XML roster structure:

  ```
  { "roster": { "forces": [ { "selections": [ ... ] } ] } }
  ```

  Attributes become keys, and repeated children become arrays.

*Do you know New Recruit's actual JSON export shape? How does it differ?*

---

### Part B: rules decisions made without the owner

**B1. Unit limits (25.03).**
- **The rule.** At most 2 copies of a datasheet at Incursion and 3 at Strike Force, doubled for BATTLELINE and
  DEDICATED TRANSPORT, and 1 for an EPIC HERO.
- **What we do.**
  - Where BSData's own limit is **lower**, we keep BSData's as the datasheet's own restriction. Three datasheets are
    affected: Patriarch, Chaplain Grimaldus and Shadowseer, each limited to 1.
  - A datasheet with no limit in BSData gets the 25.03 default.

*Right reading?*

**B2. "You must select Yvraine or the Yncarne as Warlord" (Devoted of Ynnead).** This is checked as met when the
Warlord's datasheet name appears in that error text.
*Fragile, or fine?*

**B3. Feel No Pain written as "5+*" (24.12).**
- **What the asterisk means.** BSData writes "Feel No Pain 5+*" where the condition is in the datasheet's own
  ability. Examples:
  - Custodes' Aegis of the Emperor: Feel No Pain 5+ against mortal wounds;
  - Anathema Psykana: 3+ against psychic attacks;
  - Lion El'Jonson: 4+ against psychic attacks and mortal wounds.
- **What we do.** The engine now reads those conditions from the ability text.
- **Three are still refused:**
  - the Cybernetica Datasmith and Lemartes, where the number comes from a rule outside the datasheet;
  - the Primaris Psyker, whose Feel No Pain applies only while it leads a unit.

*Is "against mortal wounds" correctly read as any mortal wound, including those from Devastating Wounds? Anything
missed?*

**B4. Conditional invulnerable saves.** An invulnerable save written "4+*" or "4+ (...)" keeps only its unconditional
part, and a save that is only conditional is dropped until that ability is implemented.
*Reasonable?*

**B5. Hunter weapon profiles.** A profile like "(Hunter: MONSTER/VEHICLE)" can only target units with those keywords.
A unit counts as having a keyword if **any** of its models has it (including a character leading it).
*Is "any model" right, or should it be "every model"?*

**B6. Titans.** The two Titanicus catalogues have no detachments and no Warlord-eligible character, so they can't be
mustered as an army. Their Titans can be taken only as allies through other factions.
*Correct for 11th edition matched play?*

**B7. Enhancements (25.04).**
- **How we read the rule.** Only CHARACTER units, except an "Upgrade"; no EPIC HEROes; one per unit (an attached unit
  counts as one); no duplicates.
- **Upgrades.** An Upgrade can be taken up to three times sharing one slot, so the 2nd and 3rd copies don't count
  toward the enhancement limit (2 at Incursion, 4 at Strike Force).

*Is that how Upgrades work?*

**B8. What we leave out of "any army".** Legends, Crusade, Boarding Actions and Combat Patrol entries; BSData's
"Crusade variant" entries (such as Emperor's Champion (Anointed)); and options hidden for game modes.
*Anything there you'd keep?*

**B9. The army faction (25.02).** An army's faction must be one of its catalogue's army faction keywords
(case-insensitive). The units it may include are whatever that catalogue offers, including its allies.
*Any faction where this goes wrong?*

---

### Part C: how the data is organised

**C1. Factions in the builder.**
- Factions are grouped as Imperium, Chaos or Xenos by the start of the BSData catalogue name. A name with none of them
  counts as Xenos: only Genestealer Cults at present.
- Space Marine chapters list under Space Marines.
- Death Guard, Emperor's Children, Thousand Sons and World Eaters are separate factions under Chaos, not sub-factions
  of Chaos Space Marines, because their catalogues don't import Chaos Space Marines.

*Does that match how players think of them?*

**C2. Updating to newer catalogue data.**
- **How a swap works.** A swap tool moves the engine to a new catalogue set. Files that name the old data (old army
  lists, scenarios and test fixtures) keep frozen copies of the old datasheets, so they still load as they did.
- **The choice we made.** The two original factions, Chaos Space Marines and Tyranids, **stay on the old data** after a
  swap until someone moves them on purpose. The bot's strength tests and saved games are built on them. Renaming them
  would break saved lists and settings.

*Sensible, or would you move everything at once and accept the breakage?*

**C3. Where to get catalogue updates.** BSData's public repositories were removed on 2026-11-12. The engine sits on a
snapshot, and a drift report compares it against Wahapedia's latest export. On 2026-12-04 it found no changes to
points, datasheets, detachments or enhancements.
*Do you know of a maintained successor or mirror for 11th edition catalogues? Is Wahapedia a safe primary source for
points?*

**C4. The Wahapedia snapshot** in the repo isn't refreshed until the next catalogue swap, so the cross-check reports
stay comparable to the pinned data.
*Agree?*

---

### Part D: the bigger open questions

**D1. How to implement thousands of unit, faction and detachment rules.**
- **The plan.** An **effect layer**: each ability is a data record built from a small set of blocks the engine
  implements once:
  - *when* it applies: always, while leading, in a phase, in an aura, once per battle, or on a trigger;
  - *who* it affects: this model or unit, friendly units with a keyword in range, the target, the attacker;
  - *what* it does: modify a characteristic or roll, grant an ability, re-roll, mortal wounds, move, shoot or fight
    out of sequence, change eligibility, return models, change CP or VP.
- **Rules that don't fit** get hand-written code.
- **Text sources.** Datasheet abilities, faction rules, detachment rules and enhancements come from BSData. Stratagems
  come from Wahapedia's export, since BSData has none.

*Good approach? What would you watch out for? Roughly what share of 40k rules do you think won't fit such blocks?*

**D2. Which factions to do first.** Chaos Space Marines and Tyranids are first, because their data and rosters are
already in.
*What order would you suggest after that, and why (popularity, rules complexity, how much they share with others,
such as the Space Marine chapters)?*

**D3. Is online multiplayer part of "complete"?** Today it's hotseat on one PC, or against the bot.
*Is networking worth planning for, given the engine is deterministic and replays already reproduce a game exactly from
its starting state and the list of actions?*

**D4. Core rules the official PDF only references.** The core rules PDF points to some rules that exist only in the
official app:
- Modifying Dice Rolls, Re-rolls, Within and Wholly Within, and Closest Model;
- Target No Longer Eligible, and Multiple Battle-shock Rolls;
- Random Characteristics.

Their wording came first from an AI, then from a third-party scrape of the app, and none has been checked against the
app itself.
*Do you know the 11th edition wording of any of these well enough to point out likely mistakes? Say how sure you are.*

**D5. A Windows test run that wasn't repeated.**
- **What failed.** The Windows build compiled cleanly, but two tests failed because Git converted a test file's line
  endings to CRLF.
- **The fix.** A `.gitattributes` rule now keeps that file's original LF line endings. It was checked by reproducing
  the problem on Linux, but the 2–3 hour Windows run wasn't repeated.

*Any risk in skipping the re-run?*

---

Thanks. A short answer per item ID (A1, B3, …) is ideal.
