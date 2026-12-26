# Batch 4.6 survey (M220, D-250)

Every rule text not applied in the Imperial Knights and Chaos Knights catalogues at M220 (167 texts, the allied units' included), the 15 texts BSData hides in infoGroups (case X9: the Bondsman abilities and the Imperial Knights Acastus Knight Porphyrion's Bastion of Firepower), the abilities of the 4 Acastus datasheets that don't load (3 texts, case X7) and Sir Hekhtur's rule (case X8), read by hand. **Cases** are the new block cases the rule needs (legend below; none: today's blocks express it, only its record is left). **Record** is the milestone that writes its record. **Keys** is how many source keys share the text (0: no key yet). **Drafted**: the reader drafted a record that parses (`wh40k_datasheet_check --rules`), kept for the record milestones in the project's handoff folder. The same rows, with each text's hash, are `batch46_survey.json`; `D250_Survey` checks that every rule not applied in the two catalogues has a row. Written once by M220, not regenerated: each record milestone applies its rows.

## Totals

| Record | Rules | Keys | Need no new case |
|---|---:|---:|---:|
| M225 | 40 | 40 | 40 |
| M226 | 50 | 50 | 50 |
| M227 | 34 | 34 | 0 |
| M228 | 55 | 42 | 0 |
| M229 | 4 | 0 | 4 |
| M230 | 3 | 2 | 0 |
| all | 186 | 168 | 94 |

"Need no new case": no case of M222, M223, M224, a sibling's shared form or the long tail (an X case is no engine work). Texts needing a case of each engine milestone (a text can need several): M222 14, M223 43, M224 30; of a sibling batch's milestone: M188 2, M189 3, M190 1, M191 5, M203 11, M204 3; the long tail (M230) 3.

## The cases

| Case | Built in | Kind | What | Rules |
|---|---|---|---|---:|
| KR1 | M222 | choice | a random selection: a choose (or doctrine) step answered by selecting an option or by rolling dice against a face table (D6 "1 or 2" / "3 or 4" / "5 or 6"; 2D6, each die one option, a duplicate no extra effect), the answer recording whether it was random; a re-roll of those dice by another rule | 3 |
| KO1 | M222 | oath | Code Chivalric's Oath: a Deed and a Quality determined at the end of the Read Mission Objectives step (KR1); the Quality's blocks for every model with the rule for the battle; the Deed's completion conditions (an enemy CHARACTER model selected at the start of the battle from the whole army, destroyed at the end of a turn; more objective markers controlled than the opponent at the end of their turn; more enemy units destroyed this battle round than its number); the first completion fulfils the Oath: the army is Honoured (an army state a filter reads) and gains 2CP, or 3CP if random, beyond 08.02's cap | 3 |
| KO2 | M222 | oath | additional Oaths at the start of your turn once the current one is fulfilled, excluding earlier picks (a random repeat picks an unpicked one), Qualities accumulating, 1CP for a later Deed | 1 |
| KO3 | M222 | oath | expended Enhancements: a limit "until refreshed", spent by its use, refreshed for every such effect of the army when the Oath is fulfilled | 5 |
| KD1 | M222 | dread | Dread abilities: numbered abilities active for the army that accumulate until the end of the battle (one from the start; at the start of battle rounds 1, 3 and 5 one selected or two random, KR1), held by every model with the rule; one extra at battle round 1; one for the bearer until your next Command phase; on D-180's doctrines ("in_addition", the army's) | 5 |
| KD2 | M222 | aura | an addition to the range of every Aura ability of a model (record and datasheet auras), not one rule by name | 1 |
| KB1 | M223 | bondsman | Bondsman: a selection family across records (each Duty selects one ARMIGER unit within 12" not affected by any Bondsman ability, its blocks held by it until your next Command phase); "affected by (the bearer's) Bondsman ability" as filter parts; the count of units under one model's selection; the selector's state read in the selected unit's effect (the Preceptor's quarry, the bearer's OC); a stratagem WHEN "when a friendly unit uses a Bondsman ability" and a TARGET of a model with the units its selection holds | 27 |
| KL1 | M223 | line | the defensive line: two 40 mm foundation markers on two selected objectives at the start of the first battle round; "on your defensive line" (a base or hull crossing any line from any part of one marker to any part of the other: the convex hull of the two circles) for friendly and enemy units; "no enemy units on your defensive line" | 10 |
| KS1 | M223 | surge | Malefic Surge: a named state of a unit (Empowered) until your next Command phase, ended by the first use of a rule that consumes it; rules usable only while it holds; "while using X" as a filter part; a rule that makes its unit make a Malefic Surge | 7 |
| KA1 | M224 | aura | auras widened: to the aura's own unit while N models of the keyword it affects are within range; a selected unit affected by every such aura of a model; units treated as within range of every aura of one unit | 3 |
| KH1 | M224 | trigger | a rule of a model that hears another friendly unit's trigger within N" of the model: selected to move (+N" M until the end of the phase), has shot (a select of the units hit) | 2 |
| KG1 | M224 | grant | a triggered grant of a core ability to the rule's own unit for less than the battle (Fights First, Feel No Pain X+, Deep Strike until your next Shooting phase); Super-Heavy Walker granted, and turned off for an effect's lifetime; Feel No Pain against attacks made by Battle-shocked models | 6 |
| KM1 | M224 | muster | muster: the army must include N or more units of a filter; select exactly N of them | 1 |
| KT1 | M224 | objective | an objective held at a Level of Control of 5 (unless it would otherwise be higher) until the opponent's is greater at the end of a phase (14.02, 14.03); "secure" of one selected objective the unit is in range of | 4 |
| KT2 | M224 | stratagem | stratagem steps: the units the WHEN's move passed over; a step made only if an earlier step destroyed models; steps run after its unit has shot; a test for each friendly unit of a filter; a reaction to being selected as a charge target; [BLAST] attacks at engaged units with a mortal wound per unmodified Hit roll of 1 | 5 |
| KT3 | M224 | action | an action started although the unit shot this phase (M174b's eligibility gains "shot") | 2 |
| KC1 | M224 | condition | "select one other" (not the rule's own unit); a rule of the models of a keyword measured from the model alone | 5 |
| KX1 | M224 | not in play | a faction's army rule keeps 22.02's "not in play" outside its army faction with a real record (replacing M167's and M180's stubs) | 2 |
| ST3v | M203 | shared | combined TARGETs (one unit and up to N, one or more, or two or more others of a filter relative to it), one selection for all targets, "can only select that enemy unit" (a variant of Astra Militarum's ST3) | 9 |
| ST6v | M191 | shared | an effect held by the WHEN's destroyer for the battle, for attacks by friendly units of a filter: a weapon ability or a re-roll (a variant of Necrons' ST6) | 2 |
| ST7v | M191 | shared | a stratagem once per battle round, once per turn, or the same unit once per battle round (a variant of Necrons' ST7) | 3 |
| DD1v | M204 | shared | Deadly Demise on 4+ instead of a 6 from a stratagem, +1 for a unit of a keyword (a variant of Astra Militarum's DD1) | 2 |
| HL1v | M188 | shared | a later step's amount from an earlier step's result: a heal per success, one roll used twice (a variant of Necrons' HL1) | 2 |
| CH2v | M189 | shared | another rule's selection changed: its count and its range (a variant of Necrons' CH2) | 2 |
| UN1v | M190 | shared | a rule for each unit of a filter at the start of the Command phase, mandatory too (a variant of Necrons' UN1) | 1 |
| AT3v | M203 | shared | an attack filter on the attack's Damage characteristic (a variant of Astra Militarum's AT3) | 1 |
| CN4 | M203 | shared | wholly within N" of a battlefield edge (Astra Militarum's CN4) | 1 |
| MS1 | M189 | shared | [RAPID FIRE X] granted (Necrons' MS1) | 1 |
| SD1 | M204 | shared | shoot on death (Astra Militarum's SD1), with Animalistic Rage's fight | 1 |
| LT1 | M230 | long tail | an objective marker with a model's aura while controlled (Tyrant's Shadow) | 1 |
| LT2 | M230 | long tail | a just-destroyed unit shoots or fights at the unit that destroyed it before its Deadly Demise, which waits for the Consolidation moves (Animalistic Rage) | 1 |
| LT3 | M230 | long tail | a unit carried inside a model that is not a TRANSPORT: its emergency disembark when the model is destroyed, the unit not destroyed until it is, core stratagems only (Sir Hekhtur) | 1 |
| X1 | faction | not in play | an Adeptus Mechanicus army rule or detachment rule on an allied datasheet: not in play in an Imperial Knights army (22.02), a "not_in_play" record | 2 |
| X3 | faction | inventory | already played: a catalogue restriction (limit_listed), a rule another record holds (rule_listed) or a core definition restated (core_definition) | 4 |
| X7 | M221 | load | the datasheet doesn't load yet (no sourced hull footprint): read from its file, its hash the text's; M221 makes it load | 3 |
| X8 | M221 | data | no datasheet: Sir Hekhtur's, from Wahapedia 000002770 (M221's correction) | 1 |
| X9 | M201 | data | a BSData infoGroup the fetch tool skips (the Bondsman texts, the Imperial Knights Porphyrion's Bastion of Firepower): no inventory key until M201 (PF1's variant, or M221 as the fallback) reads it; its hash the text's | 15 |

## Chaos Knights

| # | Kind | Detachment | Rule | Keys | Drafted | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 1 | army rule |  | Harbingers of Dread | 1 |  | KD1 KR1 KD2 KX1 | M227 |
| 2 | detachment rule | Traitoris Lance | Paragons of Terror | 1 |  | KD1 | M227 |
| 3 | detachment rule | Iconoclast Fiefdom | Wretched Thralls | 1 | yes | X3 | M225 |
| 4 | detachment rule | Lords of Dread | Tyrannical Court | 1 | yes | none | M225 |
| 5 | detachment rule | Houndpack Lance | Marked Prey | 1 |  | KM1 | M227 |
| 6 | detachment rule | Infernal Lance | Malefic Surge | 1 |  | KS1 KG1 | M227 |
| 7 | detachment rule | Helhunt Lance | Masters of the Pack | 1 |  | KA1 | M227 |
| 8 | detachment rule | Bastions of Tyranny | Annihilate the Unworthy | 1 | yes | none | M225 |
| 9 | detachment rule | Hunting Warpack | Scenting Fear | 1 | yes | none | M225 |
| 10 | stratagem | Traitoris Lance | CONQUERORS WITHOUT MERCY | 1 | yes | none | M225 |
| 11 | stratagem | Traitoris Lance | IMPERIOUS ADVANCE | 1 |  | KG1 | M227 |
| 12 | stratagem | Traitoris Lance | A LONG LEASH | 1 |  | ST3v KA1 | M227 |
| 13 | stratagem | Traitoris Lance | DISDAIN FOR THE WEAK | 1 |  | KG1 | M227 |
| 14 | stratagem | Traitoris Lance | STORM OF DARKNESS | 1 | yes | none | M225 |
| 15 | stratagem | Traitoris Lance | PTERRORSHADES | 1 |  | ST7v HL1v | M227 |
| 16 | stratagem | Iconoclast Fiefdom | AVENGE THE MASTERS! | 1 |  | ST6v | M227 |
| 17 | stratagem | Iconoclast Fiefdom | DARK SACRIFICE | 1 |  | HL1v | M227 |
| 18 | stratagem | Iconoclast Fiefdom | COURSING THRALLS | 1 | yes | none | M225 |
| 19 | stratagem | Lords of Dread | CRUSHED LIKE VERMIN | 1 |  | KT2 | M227 |
| 20 | stratagem | Lords of Dread | TROPHY HUNTER | 1 | yes | none | M225 |
| 21 | stratagem | Lords of Dread | TITANIC DUEL | 1 | yes | none | M225 |
| 22 | stratagem | Lords of Dread | RUNES OF DISDAIN | 1 | yes | none | M225 |
| 23 | stratagem | Lords of Dread | SPITEFUL DEMISE | 1 |  | DD1v | M227 |
| 24 | stratagem | Lords of Dread | CLAIMED FOR THE DARK GODS | 1 |  | KT1 | M227 |
| 25 | stratagem | Houndpack Lance | HUNGRY FOR COMBAT | 1 |  | ST3v | M227 |
| 26 | stratagem | Houndpack Lance | VOX-HOWL | 1 |  | ST7v KT2 | M227 |
| 27 | stratagem | Houndpack Lance | ANIMALISTIC RAGE | 1 |  | SD1 LT2 | M230 |
| 28 | stratagem | Houndpack Lance | ENCIRCLING PACK | 1 |  | CN4 | M227 |
| 29 | stratagem | Houndpack Lance | HARRYING HOUNDS | 1 | yes | none | M225 |
| 30 | stratagem | Houndpack Lance | CUNNING HUNTER | 1 | yes | none | M225 |
| 31 | stratagem | Infernal Lance | HELLFORGED CONSTRUCTION | 1 | yes | none | M225 |
| 32 | stratagem | Infernal Lance | PROFANE SYMBIOSIS | 1 |  | KS1 ST7v | M227 |
| 33 | stratagem | Infernal Lance | CORRUPTING TAINT | 1 |  | KS1 KT1 | M227 |
| 34 | stratagem | Infernal Lance | UNLEASH BALEFIRE | 1 |  | KT2 | M227 |
| 35 | stratagem | Infernal Lance | WARP VISION | 1 | yes | none | M225 |
| 36 | stratagem | Infernal Lance | DIABOLIC BULWARK | 1 | yes | none | M225 |
| 37 | stratagem | Helhunt Lance | FLUSH THE QUARRY | 1 |  | ST3v | M227 |
| 38 | stratagem | Helhunt Lance | MERCILESS FUSILLADE | 1 |  | ST3v | M227 |
| 39 | stratagem | Helhunt Lance | BEASTHIDE MANIFESTATION | 1 | yes | none | M225 |
| 40 | stratagem | Helhunt Lance | CONTEMPTUOUS VOLLEYS | 1 | yes | none | M225 |
| 41 | stratagem | Helhunt Lance | FERAL ARROGANCE | 1 | yes | none | M225 |
| 42 | stratagem | Helhunt Lance | GOADED BEAST | 1 | yes | none | M225 |
| 43 | stratagem | Bastions of Tyranny | RUNE-CURSED STRONGHOLD | 1 | yes | none | M225 |
| 44 | stratagem | Bastions of Tyranny | PITILESS FOCUS | 1 | yes | none | M225 |
| 45 | stratagem | Bastions of Tyranny | INTIMIDATING REMINDER | 1 | yes | none | M225 |
| 46 | stratagem | Hunting Warpack | STALKING FOCUS | 1 | yes | none | M225 |
| 47 | stratagem | Hunting Warpack | INSENSATE BLOODTHIRST | 1 | yes | none | M225 |
| 48 | stratagem | Hunting Warpack | LEASH OF THE MASTERS | 1 |  | KT3 | M227 |
| 49 | enhancement | Traitoris Lance | Malevolent Heraldry | 1 |  | KR1 KD1 | M227 |
| 50 | enhancement | Traitoris Lance | Nightmare's Master | 1 | yes | none | M225 |
| 51 | enhancement | Traitoris Lance | Tyrant's Shadow | 1 |  | KD1 KT1 LT1 | M230 |
| 52 | enhancement | Traitoris Lance | Veil of Medrengard | 1 | yes | none | M225 |
| 53 | enhancement | Iconoclast Fiefdom | Cruel Lashmaster | 1 |  | KH1 | M227 |
| 54 | enhancement | Iconoclast Fiefdom | Iconoclast Idol | 1 | yes | none | M225 |
| 55 | enhancement | Lords of Dread | Blade of Celerity | 1 |  | KG1 | M227 |
| 56 | enhancement | Lords of Dread | Blessing of the Dark Master | 1 | yes | none | M225 |
| 57 | enhancement | Lords of Dread | Mirror of Fates | 1 | yes | none | M225 |
| 58 | enhancement | Lords of Dread | Putrid Carapace | 1 | yes | none | M225 |
| 59 | enhancement | Lords of Dread | Throne Mechanicum of Skulls | 1 | yes | none | M225 |
| 60 | enhancement | Lords of Dread | Warp-borne Stalker | 1 | yes | none | M225 |
| 61 | enhancement | Houndpack Lance | Final Howl (Aura) | 1 | yes | none | M225 |
| 62 | enhancement | Houndpack Lance | Loping Predator | 1 | yes | none | M225 |
| 63 | enhancement | Houndpack Lance | Panoply of the Cursed Knights | 1 | yes | none | M225 |
| 64 | enhancement | Houndpack Lance | Preyslayer's Mantle | 1 |  | KG1 | M227 |
| 65 | enhancement | Infernal Lance | Bestial Aspect | 1 |  | KS1 | M227 |
| 66 | enhancement | Infernal Lance | Blasphemous Engine | 1 |  | KS1 | M227 |
| 67 | enhancement | Infernal Lance | Fleshmetal Fusion | 1 |  | KS1 AT3v | M227 |
| 68 | enhancement | Infernal Lance | Knight Diabolus | 1 |  | KS1 | M227 |
| 69 | enhancement | Helhunt Lance | Aspect of the Beast | 1 |  | KD1 | M227 |
| 70 | enhancement | Helhunt Lance | Hunter's Helm | 1 | yes | none | M225 |
| 71 | enhancement | Helhunt Lance | Octagram of Conjuration | 1 |  | KH1 | M227 |
| 72 | enhancement | Helhunt Lance | Throne Tyrannicus | 1 |  | KA1 | M227 |
| 73 | enhancement | Bastions of Tyranny | Hate-filled Dominion | 1 | yes | none | M225 |
| 74 | enhancement | Bastions of Tyranny | Pterrorshade Rookery | 1 | yes | none | M225 |
| 75 | enhancement | Hunting Warpack | Snarling Rivalry | 1 | yes | none | M225 |
| 76 | enhancement | Hunting Warpack | Soul-spoor Auspicator | 1 | yes | none | M225 |
| 183 | datasheet ability |  | Sunderer of Fortresses | 0 | yes | X7 | M229 |
| 184 | datasheet ability |  | Bastion of Firepower | 0 | yes | X7 | M229 |

## Imperial Knights

| # | Kind | Detachment | Rule | Keys | Drafted | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 79 | army rule |  | Code Chivalric | 2 |  | KO1 KR1 KX1 | M228 |
| 80 | detachment rule | Valourstrike Lance | Bold Gallantry | 1 | yes | none | M226 |
| 81 | detachment rule | Questor Forgepact | Cogbound Alliance | 1 | yes | X3 | M226 |
| 82 | detachment rule | Questor Forgepact | Mechanicus Allies | 1 | yes | X3 | M226 |
| 83 | detachment rule | Questor Forgepact | Sacristan Pledge | 1 |  | KC1 | M228 |
| 84 | detachment rule | Questor Forgepact | Assisted Targeting (Aura) | 1 | yes | none | M226 |
| 85 | detachment rule | Gate Warden Lance | Dauntless Defenders | 1 |  | KL1 | M228 |
| 86 | detachment rule | Gate Warden Lance | Against the Horde | 1 |  | KL1 | M228 |
| 87 | detachment rule | Questoris Companions | Heroes of Legend | 1 |  | KO2 | M228 |
| 88 | detachment rule | Questoris Companions | Valour's Reward | 1 |  | KO3 | M228 |
| 89 | detachment rule | Spearhead-at-Arms | Knightly Teachings | 1 |  | KB1 KO1 CH2v | M228 |
| 90 | detachment rule | Spearhead-at-Arms | Keywords | 1 | yes | none | M226 |
| 91 | detachment rule | Freeblade Company | Knights of Legend | 1 |  | UN1v | M228 |
| 92 | detachment rule | Freeblade Company | Feel No Pain | 1 | yes | X3 | M226 |
| 93 | detachment rule | Dominus Foebreakers | Rain of Devastation | 1 | yes | none | M226 |
| 94 | detachment rule | Throne-bonded Outriders | Driven From Their Lairs | 1 |  | KB1 | M228 |
| 95 | stratagem | Valourstrike Lance | THUNDERSTOMP | 1 | yes | none | M226 |
| 96 | stratagem | Valourstrike Lance | FULL TILT | 1 | yes | none | M226 |
| 97 | stratagem | Valourstrike Lance | TACTICAL FOIL | 1 | yes | none | M226 |
| 98 | stratagem | Valourstrike Lance | VOW OF RETRIBUTION | 1 | yes | none | M226 |
| 99 | stratagem | Valourstrike Lance | RUN THEM THROUGH! | 1 | yes | none | M226 |
| 100 | stratagem | Valourstrike Lance | ROTATE ION SHIELDS | 1 | yes | none | M226 |
| 101 | stratagem | Questor Forgepact | IN THE SHADOW OF GIANTS | 1 | yes | none | M226 |
| 102 | stratagem | Questor Forgepact | VENGEANCE OF THE MACHINE CULT | 1 |  | ST6v | M228 |
| 103 | stratagem | Questor Forgepact | OMNISSIAH’S GRACE | 1 | yes | none | M226 |
| 104 | stratagem | Gate Warden Lance | DRIVE THEM OUT! | 1 |  | KL1 | M228 |
| 105 | stratagem | Gate Warden Lance | TITANIC BOMBARDMENT | 1 |  | KL1 | M228 |
| 106 | stratagem | Gate Warden Lance | STEADFAST SUPERIORITY | 1 |  | KL1 | M228 |
| 107 | stratagem | Gate Warden Lance | MARSHAL THE DEFENCE | 1 | yes | none | M226 |
| 108 | stratagem | Gate Warden Lance | FORTRESS OF INTIMIDATION | 1 |  | KL1 KT2 | M228 |
| 109 | stratagem | Gate Warden Lance | LANCEBREAKER | 1 |  | KL1 | M228 |
| 110 | stratagem | Questoris Companions | UNSTOPPABLE WARRIOR | 1 | yes | none | M226 |
| 111 | stratagem | Questoris Companions | DRIVEN BY THE PAST | 1 | yes | none | M226 |
| 112 | stratagem | Questoris Companions | COURAGEOUS STAND | 1 | yes | none | M226 |
| 113 | stratagem | Questoris Companions | TITANIC DUEL | 1 | yes | none | M226 |
| 114 | stratagem | Questoris Companions | MOMENT OF GLORY | 1 | yes | none | M226 |
| 115 | stratagem | Questoris Companions | HERO’S TREAD | 1 |  | KT1 | M228 |
| 116 | stratagem | Spearhead-at-Arms | EXEMPLAR’S WISDOM | 1 |  | KB1 ST3v | M228 |
| 117 | stratagem | Spearhead-at-Arms | THIN THEIR RANKS | 1 |  | KB1 ST3v MS1 | M228 |
| 118 | stratagem | Spearhead-at-Arms | VIRTUE OF COURAGE | 1 |  | KB1 ST3v | M228 |
| 119 | stratagem | Spearhead-at-Arms | LET DUTY BE YOUR SHIELD | 1 | yes | none | M226 |
| 120 | stratagem | Spearhead-at-Arms | MANTLE OF THE MENTOR | 1 |  | KB1 ST3v | M228 |
| 121 | stratagem | Spearhead-at-Arms | SQUIRES OFTHE HUNT | 1 |  | KB1 ST3v | M228 |
| 122 | stratagem | Freeblade Company | STRENGTH FROM EXILE | 1 | yes | none | M226 |
| 123 | stratagem | Freeblade Company | NOBLE SACRIFICE | 1 |  | DD1v | M228 |
| 124 | stratagem | Freeblade Company | SURVIVOR OF STRIFE | 1 | yes | none | M226 |
| 125 | stratagem | Freeblade Company | POINT‑BLANK BARRAGE | 1 |  | KT2 | M228 |
| 126 | stratagem | Freeblade Company | FLANKING MANOEUVRES | 1 | yes | none | M226 |
| 127 | stratagem | Freeblade Company | FULL TILT | 1 | yes | none | M226 |
| 128 | stratagem | Dominus Foebreakers | GROUND-SHAKING STRIDES | 1 | yes | none | M226 |
| 129 | stratagem | Dominus Foebreakers | FOEBREAKER FIRESTORM | 1 | yes | none | M226 |
| 130 | stratagem | Dominus Foebreakers | FIRE SHOCKED | 1 | yes | none | M226 |
| 131 | stratagem | Throne-bonded Outriders | HONOURED TO SERVE | 1 |  | KT3 | M228 |
| 132 | stratagem | Throne-bonded Outriders | NEURAL LASH | 1 | yes | none | M226 |
| 133 | stratagem | Throne-bonded Outriders | HELM CONDITIONING | 1 |  | KB1 CH2v | M228 |
| 142 | enhancement | Valourstrike Lance | Bearer of the Evanescent Ion | 1 |  | KC1 | M228 |
| 143 | enhancement | Valourstrike Lance | Bearer of the Iron Chalice | 1 |  | KC1 KO1 | M228 |
| 144 | enhancement | Valourstrike Lance | Bearer of the Judicant's Helm | 1 |  | KC1 | M228 |
| 145 | enhancement | Valourstrike Lance | Bearer of the Lancer's Sigil | 1 |  | KC1 | M228 |
| 146 | enhancement | Questor Forgepact | Knight of the Opus Machina (Aura) | 1 | yes | none | M226 |
| 147 | enhancement | Questor Forgepact | Magos Questoris | 1 | yes | none | M226 |
| 148 | enhancement | Gate Warden Lance | Acquisitor-at-Arms | 1 |  | KL1 KB1 | M228 |
| 149 | enhancement | Gate Warden Lance | Augury Halo | 1 |  | KL1 | M228 |
| 150 | enhancement | Gate Warden Lance | Purgation's Hand | 1 |  | KL1 | M228 |
| 151 | enhancement | Gate Warden Lance | Vengeful Tread | 1 | yes | none | M226 |
| 152 | enhancement | Questoris Companions | Crushing Condemnation | 1 |  | KO3 | M228 |
| 153 | enhancement | Questoris Companions | Herald of Triumph | 1 |  | KO3 | M228 |
| 154 | enhancement | Questoris Companions | Pennant of Silvered Fury | 1 |  | KO3 | M228 |
| 155 | enhancement | Questoris Companions | Wyrmslayer Divination | 1 |  | KO3 | M228 |
| 156 | enhancement | Spearhead-at-Arms | Fables of Nightmare | 1 |  | KB1 | M228 |
| 157 | enhancement | Spearhead-at-Arms | Martial Tuition | 1 |  | KB1 | M228 |
| 158 | enhancement | Spearhead-at-Arms | Mentor's Pride | 1 |  | KB1 | M228 |
| 159 | enhancement | Spearhead-at-Arms | Tales of Heroism | 1 |  | KB1 | M228 |
| 160 | enhancement | Freeblade Company | Bringer of Justice | 1 | yes | none | M226 |
| 161 | enhancement | Freeblade Company | Hunter's Eye | 1 | yes | none | M226 |
| 162 | enhancement | Freeblade Company | Mysterious Guardian | 1 |  | KG1 | M228 |
| 163 | enhancement | Freeblade Company | Sanctuary | 1 | yes | none | M226 |
| 164 | enhancement | Dominus Foebreakers | Archeotech Autoloaders | 1 | yes | none | M226 |
| 165 | enhancement | Dominus Foebreakers | Blessed Plate | 1 | yes | none | M226 |
| 166 | enhancement | Throne-bonded Outriders | Ancestral Overbleed | 1 | yes | none | M226 |
| 167 | enhancement | Throne-bonded Outriders | Gyro-optimised Actuators | 1 | yes | none | M226 |
| 168 | datasheet ability |  | Paladin’s Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 169 | datasheet ability |  | Errant's Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 170 | datasheet ability |  | Gallant's Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 171 | datasheet ability |  | Warden's Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 172 | datasheet ability |  | Crusader's Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 173 | datasheet ability |  | Mentor (Bondsman) | 0 |  | KB1 X9 | M228 |
| 174 | datasheet ability |  | Bastion of Firepower | 0 | yes | X9 | M229 |
| 175 | datasheet ability |  | Lancer’s Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 176 | datasheet ability |  | Castigator’s Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 177 | datasheet ability |  | Acheron’s Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 178 | datasheet ability |  | Atrapos’ Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 179 | datasheet ability |  | Magaera’s Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 180 | datasheet ability |  | Styrix’s Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 181 | datasheet ability |  | Warden's Duty (Bondsman) | 0 |  | KB1 X9 | M228 |
| 182 | army rule |  | Bondsman | 0 |  | KB1 X9 | M228 |
| 185 | datasheet ability |  | Sunderer of Fortresses | 0 | yes | X7 | M229 |
| 186 | datasheet ability |  | USING SIR HEKHTUR | 0 |  | LT3 X8 | M230 |

## The allied units the Imperial Knights catalogue offers

| # | Kind | Detachment | Rule | Keys | Drafted | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 77 | army rule |  | Doctrina Imperatives | 1 | yes | X1 | M226 |
| 78 | army rule |  | Baffling Data Screed | 1 | yes | X1 | M226 |
| 134 | datasheet ability |  | Galvanic Field | 1 | yes | none | M226 |
| 135 | datasheet ability |  | Defend the Divine Work | 1 | yes | none | M226 |
| 136 | datasheet ability |  | Control Edict | 1 | yes | none | M226 |
| 137 | datasheet ability |  | Servo-skull Uplink | 1 | yes | none | M226 |
| 138 | datasheet ability |  | Objective Scouted | 1 | yes | none | M226 |
| 139 | datasheet ability |  | Rad-saturation (Aura) | 1 | yes | none | M226 |
| 140 | datasheet ability |  | Lord of the Machine Cult | 1 | yes | none | M226 |
| 141 | datasheet ability |  | Data-spike | 1 | yes | none | M226 |
