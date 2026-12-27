# Batch 4.4 survey (M184, D-210)

Every rule text not applied in the Necrons catalogue at M184 (`data/catalogues/necrons.json`: 201 texts, 203 keys; no allied unit's rule is open), the abilities of the 3 datasheets that don't load yet (6 texts, case X7: M185 makes them load), the four Necrodermal Bindings BSData lacks (case X4: Wahapedia's enhancements, M185 adds them) and the three Triarch Abilities BSData's fetch skips (case PF1: Astra Militarum's M201 reads them), read by hand. **Cases** are the new block cases a text needs beyond the record format at M184 (D-148 to D-200); a text with none is written from today's blocks. **Engine** names the milestones that build its cases (ours, or Astra Militarum's M201, M203 and M204, which build the shared forms: the coordinator's ruling of 2026-12-26), **Record** the milestone that writes its record (an engine milestone writes its own rows' records, D-210 ruling 1; a row whose cases span milestones is written by the latest). **Reader** is the sentence-form reader's verdict (D-157; `not_measured`: not run). The machine-readable copy is `batch44_survey.json`, checked by `D210_Survey`. Structure only: no rule text.

## Totals

| Record | Rules | Keys | Need no new case |
|---|---:|---:|---:|
| M184 | 1 | 1 | 1 |
| M185 | 6 | 6 | 6 |
| M186 | 69 | 69 | 69 |
| M187 | 53 | 55 | 53 |
| M188 | 11 | 11 | 0 |
| M189 | 16 | 16 | 0 |
| M190 | 16 | 12 | 0 |
| M191 | 14 | 14 | 0 |
| M192 | 12 | 12 | 0 |
| M193 | 8 | 8 | 0 |
| M194 | 9 | 6 | 0 |
| all | 215 | 210 | 129 |

"Need no new case": no case of an engine milestone (M188-M192, M194, Astra Militarum's M201, M203, M204) or of the long tail (M193): an X case is no engine work. Texts needing a case of each engine milestone (a text can need several): M188 17, M189 17, M190 19, M191 15, M192 12, M194 3, M201 4, M203 2, M204 1; the long tail (M193) 8.

## The cases

| Case | Built in | Kind | What | Rules |
|---|---|---|---|---:|
| RP1 | M188 | activation | Reanimation Protocols as a named activation: the army rule's heal of D3 wounds run at the end of the Command phase for each unit with it, and by an 'activate' step of other rules (stratagems, abilities, auras) for the subject unit; the activation a trigger other rules hear ('each time this unit's Reanimation Protocols activate') | 13 |
| RP2 | M188 | activation | an activation's heal changed by another rule: an additional D3 (an aura), N more wounds on a condition (a CRYPTEK unit, a CHARACTER leading), +1 to its roll, a re-roll of its dice | 6 |
| RP3 | M188 | activation | an activation for each unit in Strategic Reserves, and for a unit a step selected | 1 |
| HL1 | M188 | heal | a heal of the rule's own model by the mortal wounds the step before inflicted ('regains up to that many lost wounds') | 1 |
| SM1 | M188 | selection | one model selected (not a unit), within N" of some models of the rule's unit, each model once per turn across the side's uses: healed by up to D3, or given a keyword for the phase | 2 |
| CN6 | M189 | condition | an AP improvement not cumulative with any other modifier that improves AP, whatever its source | 1 |
| CN7 | M189 | condition | a charge target within Engagement Range of one or more friendly units (a Charge roll modifier's filter) | 1 |
| CN8 | M189 | condition | an objective marker the opponent controls (14.02), beside today's controlled / not_controlled / none | 1 |
| CN10 | M189 | condition | a filter branch with a range measured from the rule's model (none_of: Lone Operative units not part of an Attached unit and not within 12") | 1 |
| CN11 | M189 | condition | a named model's wounds remaining read for its whole unit; A multiplied or halved (a named weapon's, a model's weapons') | 2 |
| CN12 | M189 | condition | the rule's own unit among the charge targets of a charging enemy unit (a selects_charge_targets ability) | 1 |
| CN13 | M189 | condition | an effect held while its bearer is on the battlefield or in Strategic Reserves; a trigger's units measured from the bearer's whole unit | 2 |
| CH2 | M189 | choice | another rule's choice or selection changed: an extra selection each time, options added for the bearer's unit, a count raised by N | 6 |
| MS1 | M189 | misc | the opponent loses N CP if they have any; [RAPID FIRE X] granted to a unit's ranged weapons | 2 |
| UN1 | M190 | unravelling | an optional rule at the start of each phase made for each unit of a filter (each NECRONS MONSTER unit can suffer 3 mortal wounds to widen its aura to 9" for the phase) | 1 |
| UN2 | M190 | unravelling | a unit's state as it stood at the start of the phase (unravelling: within an enemy Distortion Fields aura at the start of the phase) | 3 |
| UN3 | M190 | unravelling | a fight-on-death roll modifier read on the attacking unit (+1 if the attacking unit is unravelling) | 1 |
| UN4 | M190 | unravelling | a forced Desperate Escape limited to the WHEN's unit and that one Fall Back move | 1 |
| LT17 | M190 | muster | Pantheon of Woe's Necrodermal Bindings: the relevant binding compulsory for each NECRONS MONSTER unit, its points added (the four enhancements from Wahapedia, case X4; M185 adds them to the catalogue) | 5 |
| AU1 | M190 | aura | another rule's aura range raised by a triggered effect for the battle, cumulative to a maximum | 1 |
| PM1 | M190 | area | the Power Matrix: the army's deployment zone, plus No Man's Land and the opponent's deployment zone for a phase while, at its start, the army controls at least half the objective markers there; 'wholly within your Power Matrix' as a filter part (a while, a TARGET, a trigger's units) | 4 |
| EG1 | M190 | set-up | Eternity Gate: a friendly unit on the battlefield or in Strategic Reserves (not embarked) selected, placed into Strategic Reserves, then set up by an ingress move wholly within N" of the rule's unit and unengaged instead of more than 8" away, the opponent's zone allowed; no charge move that turn | 1 |
| EG2 | M190 | set-up | 'set up this turn by a named rule' as a condition (a TARGET, a while), and that rule's charge bar lifted | 3 |
| EG3 | M190 | set-up | a unit set back up wholly within N" of a model a stratagem selected, unengaged | 1 |
| ST4 | M191 | stratagem | a WHEN of two moments: an enemy unit has shot (the opponent's Shooting phase) or has fought; a TARGET that lost models to those attacks after either | 4 |
| ST5 | M191 | stratagem | a TARGET that is a model of a keyword the attacking unit's attacks just destroyed, usable though destroyed, whether or not its unit survives | 3 |
| ST6 | M191 | stratagem | a stratagem's effect held by the WHEN's enemy unit (a weapon ability for the phase), or army-wide against it for the battle | 3 |
| ST7 | M191 | stratagem | the restrictions 'once per turn' and 'once per battle round' | 3 |
| ST8 | M191 | stratagem | a TARGET within N" of the WHEN's unit on targets_selected and destroys_unit WHENs | 3 |
| ST9 | M191 | trigger | 'the first time this turn': a WHEN that fires once per turn, and a mandatory triggered effect limited to once per turn | 2 |
| ST10 | M191 | stratagem | a second TARGET part (one friendly model of a keyword) kept under a name for the effect | 1 |
| ST11 | M191 | stratagem | an objective marker chosen within N" of the TARGET model and kept as the army's, read by other friendly units' attacks | 1 |
| ST12 | M191 | stratagem | a WHEN 'the opponent's WARLORD is destroyed' (any cause, any phase), and an effect on every enemy unit for the battle (units in Strategic Reserves included) | 1 |
| ST14 | M191 | stratagem | an eligible block held by a selected unit (eligible to shoot after Falling Back) | 1 |
| CN9 | M191 | condition | attacks that made a unit Below Half-strength (beside 'destroyed'), as a trigger's condition and a WHEN; an army-wide effect for the turn made by one unit's trigger | 2 |
| SL1 | M192 | selection | selections: the units the attacks wounded, units wholly within N" of the rule's unit, an enemy unit engaged with the model a step destroyed, and a triggered rule heard for a selected enemy unit with a lifetime of its own | 4 |
| MV6 | M192 | move | a Normal move of up to M ending as close as possible to the WHEN's unit, made if possible (not a condition of the TARGET) | 1 |
| MV7 | M192 | move | an Advance move with no maximum distance (no Advance roll), ending more than N" from every enemy unit | 1 |
| MV8 | M192 | move | into Strategic Reserves with an arrival forced in the next Movement phase, battle round 1 included, with a set-up permission and a core ability for a lifetime (on M181b's forced arrival) | 2 |
| MV9 | M192 | move | a surge move after any enemy unit's shooting (snap shooting and a rule's shooting too), toward the closest enemy unit excluding AIRCRAFT | 1 |
| MV10 | M192 | move | a rule's charge at one or more of several selected enemy units, with the Charge bonus | 1 |
| MV11 | M192 | transport | a rule's embark of a selected unit into the rule's own TRANSPORT | 1 |
| RL1 | M192 | roll | Advance and Charge rolls halved | 1 |
| RL3 | M192 | roll | a Critical Hit on an unmodified 5+ for attacks against a unit by any attacker of the side; a roll modifier read on a selected unit | 2 |
| CH1 | M192 | choice | a choice the opponent makes, its options with lifetimes of their own; a datasheet ability heard when its model targets a unit with a named weapon (targets_selected) | 1 |
| LT13 | M193 | long tail | a unit joining a CRYPTEK-led bodyguard unit at Declare Battle Formations (its models part of the bodyguard, Starting Strength raised; one CRYPTOTHRALLS or TOMB CRAWLERS unit per unit): muster checks, the builder, random rosters, the importer (Astra Militarum's Loyal Protector is its sibling: whoever builds first, the other reuses) | 3 |
| LT14 | M193 | long tail | a destroyed CHARACTER model set up at the end of the phase as a unit of its own (Starting Strength 1, half its wounds), once per model per battle | 1 |
| LT15 | M193 | long tail | a model swapped into the place of another friendly CHARACTER model (that model destroyed, its rules ignored), the swapped model leading its unit | 1 |
| LT16 | M193 | long tail | a FORTIFICATION set up without coherency (each model wholly within 12" of another), each model then a unit of its own | 1 |
| CH3 | M194 | choice | a group of weapons selected when the model is selected to shoot (up to N different C'tan Powers weapons, the rest unusable that phase; one while damaged) | 2 |
| AU2 | M194 | aura | an aura granting a core ability (Feel No Pain 6+ to friendly NECRONS INFANTRY units in range) | 1 |
| AT3 | M203 | shared | the target within half range (Astra Militarum's AT3, built by M203) | 1 |
| ST3 | M203 | shared | a rule's shooting at a unit other than the trigger's: here the enemy unit that destroyed the WHEN's unit (a variant of Astra Militarum's ST3, built by M203) | 1 |
| DD1 | M204 | shared | Deadly Demise on a 3+ instead of a 6, as a stratagem's effect on the destroyed model for the phase (Astra Militarum's DD1, built by M204) | 1 |
| PF1 | M201 | shared | the fetch tool reading BSData profile types it skips: "C'tan Powers" as ranged weapons of a named group, "Triarch Abilities" as abilities (Astra Militarum's PF1, built by M201) | 4 |
| X2 | M184 | out | Crucible content: a "not_in_play": {"crucible": true} record (D-178), written by M184 | 1 |
| X3 | faction | already played | already played: a core rule's definition BSData attaches as an ability (an inert core_definition record), or an aura a detachment rule carries whole (Distortion Fields, BSData hides it outside Pantheon of Woe: an inert detachment_listed record) | 2 |
| X4 | faction | source | Wahapedia's text where BSData's leaves it out: Voice of the Triarch's three abilities; the four Necrodermal Bindings (enhancements BSData lacks) | 5 |
| X7 | M185 | load | the datasheet doesn't load yet (a hull without a footprint): read from its file, its hash the text's, the reader not run; M185 makes it load | 6 |
| X11 | M185 | data | 'This model cannot be given Enhancements': BSData's missing Enhancements link read by the fetch tool as a muster fact | 1 |
| X12 | M185 | data | transport capacities the fetch tool can't read: a capacity in units (Night Scythe), and alternatives (Ghost Ark) | 1 |
| CN14 | M189 | condition | within N" of friendly models of a keyword measured to those models, not to their whole unit (a CRYPTEK model leading another unit counts from itself alone); the twin of the Knights' KC1, which measures from a keyword's model alone | 1 |
| MV12 | M192 | move | a rule heard each time its unit ends a Normal move of any phase (a rule's out-of-phase Normal move too, which fires no ends_move: app 07.02.01): ends_any_move with a move type, the enemy units the move passed over selectable | 1 |
| LT18 | M193 | long tail | a rule's shooting as if it were your Shooting phase in the Reinforcements step of the opponent's Movement phase, once per turn, only at the enemy unit just set up from Reserves within N" of and visible to the rule's unit, if it is an eligible target (RuleShoot and the attacks refuse any phase but the Shooting phase) | 1 |
| LT19 | M193 | long tail | a rule's shooting after an enemy unit has shot (has_shot) by one model of the rule's unit that is within N" of the unit the attacks targeted, measured as that unit stands once the enemy unit has shot (the targets as they stood when targeted are D-175's has_shot condition; a step condition measured from the targets now is a new form) | 1 |
| X13 | M185 | data | a datasheet whose unit can't be built: BSData lists one model type twice, each 1-1, so the unit's two models fail 02.06's count (Canoptek Tomb Crawlers); a fetch-tool or corrections fix | 1 |

## Army rules

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 1 | army_rule | Reanimation Protocols | 1 | in_part | RP1 | M188 | M188 |
| 2 | army_rule | My Will Be Done | 1 | whole |  |  | M186 |
| 3 | army_rule | Necrodermis | 1 | whole |  |  | M186 |
| 4 | army_rule | Enslaved Star God | 1 | not_at_all |  |  | M186 |
| 5 | army_rule | Distortion Fields (Aura) | 1 | in_part | X3 |  | M186 |

## Awakened Dynasty

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 6 | detachment_rule | Command Protocols | 1 | whole |  |  | M186 |
| 18 | stratagem | PROTOCOL OF THE CONQUERING TYRANT | 1 | in_part | AT3 | M203 | M194 |
| 19 | stratagem | PROTOCOL OF THE HUNGRY VOID | 1 | in_part | CN6 | M189 | M189 |
| 20 | stratagem | PROTOCOL OF THE ETERNAL REVENANT | 1 | in_part | ST5, LT14 | M191 | M193 |
| 21 | stratagem | PROTOCOL OF THE VENGEFUL STARS | 1 | in_part | ST3 | M203 | M194 |
| 22 | stratagem | PROTOCOL OF THE SUDDEN STORM | 1 | in_part |  |  | M186 |
| 23 | stratagem | PROTOCOL OF THE UNDYING LEGIONS | 1 | in_part | RP1, RP2, ST4 | M188, M191 | M191 |
| 164 | enhancement | Enaegic Dermal Bond | 1 | in_part |  |  | M186 |
| 165 | enhancement | Nether-realm Casket | 1 | in_part |  |  | M186 |
| 166 | enhancement | Phasal Subjugator | 1 | in_part |  |  | M186 |
| 167 | enhancement | Veil of Darkness | 1 | in_part | MV8 | M192 | M192 |

## Annihilation Legion

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 7 | detachment_rule | Annihilation Protocol | 1 | in_part |  |  | M186 |
| 24 | stratagem | MASKS OF DEATH | 1 | whole |  |  | M186 |
| 25 | stratagem | INSANITY’S IRE | 1 | in_part |  |  | M186 |
| 26 | stratagem | BLOOD-FUELLED CRUELTY | 1 | whole | MV6 | M192 | M192 |
| 27 | stratagem | PITILESS HUNTERS | 1 | in_part |  |  | M186 |
| 28 | stratagem | MURDEROUS REANIMATION | 1 | in_part | RP1, CN9 | M188, M191 | M191 |
| 29 | stratagem | THE SPOOR OF FRAILTY | 1 | in_part |  |  | M186 |
| 168 | enhancement | Eldritch Nightmare | 1 | in_part |  |  | M186 |
| 169 | enhancement | Eternal Madness | 1 | in_part |  |  | M186 |
| 170 | enhancement | Ingrained Superiority | 1 | whole |  |  | M186 |
| 171 | enhancement | Soulless Reaper | 1 | in_part | CN13 | M189 | M189 |

## Canoptek Court

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 8 | detachment_rule | Power Matrix | 1 | in_part | PM1 | M190 | M190 |
| 30 | stratagem | CURSE OF THE CRYPTEK | 1 | in_part | ST4, ST5, ST6 | M191 | M191 |
| 31 | stratagem | CYNOSURE OF ERADICATION | 1 | in_part | PM1 | M190 | M190 |
| 32 | stratagem | SOLAR PULSE | 1 | in_part | ST11 | M191 | M191 |
| 33 | stratagem | SUBOPTIMAL FACADE | 1 | in_part | RP1, PM1 | M188, M190 | M190 |
| 34 | stratagem | COUNTERTEMPORAL SHIFT | 1 | in_part |  |  | M186 |
| 35 | stratagem | REACTIVE SUBROUTINES | 1 | whole |  |  | M186 |
| 172 | enhancement | Autodivinator | 1 | in_part |  |  | M186 |
| 173 | enhancement | Dimensional Sanctum | 1 | whole |  |  | M186 |
| 174 | enhancement | Hyperphasic Fulcrum | 1 | in_part | PM1 | M190 | M190 |
| 175 | enhancement | Metalodermal Tesla Weave | 1 | in_part | CN12 | M189 | M189 |

## Obeisance Phalanx

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 9 | detachment_rule | Worthy Foes | 1 | in_part |  |  | M186 |
| 36 | stratagem | NANOASSEMBLY PROTOCOLS | 1 | whole |  |  | M186 |
| 37 | stratagem | SUFFER NO RIVAL | 1 | whole |  |  | M186 |
| 38 | stratagem | ENSLAVED ARTIFICE | 1 | whole |  |  | M186 |
| 39 | stratagem | SENTINELS OF ETERNITY | 1 | in_part |  |  | M186 |
| 40 | stratagem | YOUR TIME IS NIGH | 1 | in_part | ST12 | M191 | M191 |
| 41 | stratagem | TERRITORIAL OBSESSION | 1 | whole |  |  | M186 |
| 176 | enhancement | Eternal Conqueror | 1 | whole |  |  | M186 |
| 177 | enhancement | Honourable Combatant | 1 | in_part | MS1 | M189 | M189 |
| 178 | enhancement | Unflinching Will | 1 | whole |  |  | M186 |
| 179 | enhancement | Warrior Noble | 1 | whole |  |  | M186 |

## Hypercrypt Legion

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 10 | detachment_rule | Hyperphasing | 1 | in_part | CH2 | M189 | M189 |
| 42 | stratagem | HYPERPHASIC RECALL | 1 | in_part | ST4, ST10, EG3 | M190, M191 | M191 |
| 43 | stratagem | REANIMATION CRYPTS | 1 | in_part | RP1, RP3 | M188 | M188 |
| 44 | stratagem | COSMIC PRECISION | 1 | in_part |  |  | M186 |
| 45 | stratagem | DIMENSIONAL CORRIDOR | 1 | in_part | EG2 | M190 | M190 |
| 46 | stratagem | ENTROPIC DAMPING | 1 | in_part | ST6, ST8 | M191 | M191 |
| 47 | stratagem | QUANTUM DEFLECTION | 1 | in_part |  |  | M186 |
| 180 | enhancement | Arisen Tyrant | 1 | in_part |  |  | M186 |
| 181 | enhancement | Dimensional Overseer | 1 | in_part | CH2, CN13 | M189 | M189 |
| 182 | enhancement | Hyperspatial Transfer Node | 1 | in_part |  |  | M186 |
| 183 | enhancement | Osteoclave Fulcrum | 1 | whole |  |  | M186 |

## Starshatter Arsenal

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 11 | detachment_rule | Relentless Onslaught | 1 | in_part |  |  | M186 |
| 48 | stratagem | UNYIELDING FORMS | 1 | in_part |  |  | M186 |
| 49 | stratagem | MERCILESS RECLAMATION | 1 | whole |  |  | M186 |
| 50 | stratagem | DIMENSIONAL TUNNEL | 1 | in_part |  |  | M186 |
| 51 | stratagem | CHRONOSHIFT | 1 | in_part |  |  | M186 |
| 52 | stratagem | REACTIVE REPOSITION | 1 | in_part |  |  | M186 |
| 53 | stratagem | ENDLESS SERVITUDE | 1 | in_part | RP1 | M188 | M188 |
| 184 | enhancement | Chrono-impedance Fields | 1 | in_part |  |  | M186 |
| 185 | enhancement | Demanding Leader | 1 | in_part | ST14 | M191 | M191 |
| 186 | enhancement | Dread Majesty | 1 | in_part |  |  | M186 |
| 187 | enhancement | Miniaturised Nebuloscope | 1 | whole |  |  | M186 |

## Cryptek Conclave

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 12 | detachment_rule | Technosorcerous Augmentations | 1 | in_part | CH2 | M189 | M189 |
| 54 | stratagem | MOLECULAR TARGETING | 1 | in_part |  |  | M186 |
| 55 | stratagem | UNTAPPED POWER | 1 | in_part | CH2 | M189 | M189 |
| 56 | stratagem | SYNERGISTIC EMPOWERMENT | 1 | in_part | SM1 | M188 | M188 |
| 57 | stratagem | POTENTIALITY SYPHON | 1 | in_part | RP1, RP2 | M188 | M188 |
| 58 | stratagem | MICROSCARAB SWARM | 1 | in_part |  |  | M186 |
| 59 | stratagem | ANIMUS CURSE | 1 | in_part | ST4, ST5, ST6 | M191 | M191 |
| 188 | enhancement | Atomic Disintegrators | 1 | in_part | CH2 | M189 | M189 |
| 189 | enhancement | Gauntlet of Compression | 1 | in_part |  |  | M186 |
| 190 | enhancement | Gravitic Bolas | 1 | in_part |  |  | M186 |
| 191 | enhancement | Quantum Abacus | 1 | in_part |  |  | M186 |

## Cursed Legion

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 13 | detachment_rule | Cold Fervour | 1 | in_part | CN9, ST9 | M191 | M191 |
| 60 | stratagem | SPREADING MADNESS | 1 | in_part | CN7 | M189 | M189 |
| 61 | stratagem | METHODICAL MURDER | 1 | whole |  |  | M186 |
| 62 | stratagem | IMAGE OF DEATH | 1 | whole |  |  | M186 |
| 63 | stratagem | UNNATURAL AGGRESSION | 1 | in_part | MV10 | M192 | M192 |
| 64 | stratagem | DRIVEN TO BUTCHERY | 1 | in_part | ST7 | M191 | M191 |
| 65 | stratagem | MORTIS PROTOCOLS | 1 | in_part | RP1, ST8, ST9 | M188, M191 | M191 |
| 192 | enhancement | Cursed Circlet | 1 | in_part | MV9 | M192 | M192 |
| 193 | enhancement | Destroyer Ankh | 1 | in_part |  |  | M186 |
| 194 | enhancement | Mark of the Nekrosor | 1 | whole |  |  | M186 |
| 195 | enhancement | Murdermind | 1 | whole |  |  | M186 |

## Pantheon of Woe

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 14 | detachment_rule | Cosmic Distortion | 1 | in_part | UN1, LT17 | M190 | M190 |
| 66 | stratagem | CHRONODISTORTION | 1 | in_part | UN3 | M190 | M190 |
| 67 | stratagem | ENTROPHASIC AURA TARGETING | 1 | in_part | UN2 | M190 | M190 |
| 68 | stratagem | MASS TRANSMOGRIFICATION | 1 | in_part | RP1, UN2, ST7, ST8 | M188, M190, M191 | M191 |
| 69 | stratagem | DISHARMONISATION CASCADE | 1 | in_part | DD1 | M204 | M194 |
| 70 | stratagem | MOLECULAR EROSION | 1 | in_part | UN2, ST7 | M190, M191 | M191 |
| 71 | stratagem | PHASE MELDING | 1 | in_part | UN4 | M190 | M190 |
| W1 | enhancement | Singularity Matrix | 0 | not_measured | X4, LT17 | M190 | M190 |
| W2 | enhancement | Quantum Goad | 0 | not_measured | X4, LT17 | M190 | M190 |
| W3 | enhancement | Animus Damper | 0 | not_measured | X4, LT17 | M190 | M190 |
| W4 | enhancement | Reletavistic Tether | 0 | not_measured | X4, LT17 | M190 | M190 |

## Hand of the Dynasty

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 15 | detachment_rule | Hypermotility Protocols | 1 | not_at_all |  |  | M186 |
| 72 | stratagem | DOMINANCE PROTOCOLS | 1 | in_part |  |  | M186 |
| 73 | stratagem | WILL OF THE CONQUEROR | 1 | in_part |  |  | M186 |
| 74 | stratagem | NANOSATURATION | 1 | in_part |  |  | M186 |
| 196 | enhancement | Enlivened Sentinels | 1 | whole |  |  | M186 |
| 197 | enhancement | Tools of Dominion | 1 | in_part | MS1 | M189 | M189 |

## Skyshroud Spearhead

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 16 | detachment_rule | Transdimensional Deployment | 1 | in_part |  |  | M186 |
| 75 | stratagem | EVASIVE PROTOCOLS | 1 | in_part |  |  | M186 |
| 76 | stratagem | SWIFT AS DEATH | 1 | in_part |  |  | M186 |
| 77 | stratagem | OMNILOCKED STRAFING | 1 | in_part |  |  | M186 |
| 198 | enhancement | Deepening Madness | 1 | whole |  |  | M186 |
| 199 | enhancement | Recursive Reanimation | 1 | not_at_all | RP1, RP2 | M188 | M188 |

## The Phaeron's Armoury

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 17 | detachment_rule | Empowered Engines | 1 | not_at_all |  |  | M186 |
| 78 | stratagem | PARTICLE PULSE | 1 | in_part |  |  | M186 |
| 79 | stratagem | COSMIC STORM | 1 | in_part |  |  | M186 |
| 80 | stratagem | SUBSURFACE QUANTUMWEAVE | 1 | in_part |  |  | M186 |
| 200 | enhancement | Mortality Shroud (Aura) | 1 | not_at_all |  |  | M186 |
| 201 | enhancement | Prelocational Optimiser | 1 | in_part | EG2 | M190 | M190 |

## Datasheet and wargear abilities

| # | Kind | Name | Keys | Reader | Cases | Engine | Record |
|---|---|---|---:|---|---|---|---|
| 81 | datasheet_ability | Grand Strategist | 1 | whole |  |  | M187 |
| 82 | datasheet_ability | Lord of the Storm | 1 | in_part |  |  | M187 |
| 83 | datasheet_ability | Master Chronomancer | 1 | in_part |  |  | M187 |
| 84 | datasheet_ability | The Stars Are Right | 1 | in_part | CN11 | M189 | M189 |
| 85 | datasheet_ability | Illuminor | 1 | in_part |  |  | M187 |
| 86 | datasheet_ability | Mechanical Augmentation (Aura) | 1 | whole |  |  | M187 |
| 87 | datasheet_ability | Atomic Energy Manipulator | 1 | in_part | AU1 | M190 | M190 |
| 88 | datasheet_ability | Ancient Collector | 1 | in_part |  |  | M187 |
| 89 | datasheet_ability | Surrogate Hosts | 1 | in_part | LT15 |  | M193 |
| 90 | datasheet_ability | Adaptive Strategy | 1 | whole |  |  | M187 |
| 91 | datasheet_ability | Engrammatic Logic | 1 | in_part |  |  | M187 |
| 92 | datasheet_ability | United In Destruction | 1 | whole |  |  | M187 |
| 93 | datasheet_ability | Crimson Harvest | 1 | whole |  |  | M187 |
| 94 | datasheet_ability | Destroyer Cult | 1 | in_part |  |  | M187 |
| 95 | datasheet_ability | Driven by Hatred | 1 | whole |  |  | M187 |
| 96 | datasheet_ability | Carrier Wave (Aura) | 1 | whole |  |  | M187 |
| 97 | datasheet_ability | Advanced Quantum Shielding | 1 | in_part |  |  | M187 |
| 98 | datasheet_ability | Implacable Resilience | 1 | in_part |  |  | M187 |
| 99 | datasheet_ability | Rites of Reanimation | 1 | whole |  |  | M187 |
| 100 | datasheet_ability | Technomancer | 1 | in_part | SM1 | M188 | M188 |
| 101 | datasheet_ability | Nightmare Shroud (Aura) | 1 | in_part |  |  | M187 |
| 102 | datasheet_ability | Harbinger of Despair | 1 | in_part |  |  | M187 |
| 103 | datasheet_ability | Timesplinter Mantle | 1 | in_part |  |  | M187 |
| 104 | datasheet_ability | Chronometron | 1 | in_part |  |  | M187 |
| 105 | datasheet_ability | Harbinger of Destruction | 1 | in_part |  |  | M187 |
| 106 | datasheet_ability | Living Lightning | 1 | in_part | CN10 | M189 | M189 |
| 107 | datasheet_ability | Their Number is Legion | 1 | in_part | RP1, RP2 | M188 | M188 |
| 108 | datasheet_ability | Implacable Eradication | 1 | whole |  |  | M187 |
| 109 | datasheet_ability | Nanoscarab Reanimation Beam (Aura) | 1 | in_part | RP1, RP2 | M188 | M188 |
| 110 | datasheet_ability | Inescapable Death | 1 | in_part |  |  | M187 |
| 111 | datasheet_ability | Multi-threat Eliminator | 1 | in_part | LT19 |  | M193 |
| 112 | datasheet_ability | Guardian Protocols | 1 | in_part |  |  | M187 |
| 113 | datasheet_ability | Hyperspace Hunters | 1 | in_part | LT18 |  | M193 |
| 114 | datasheet_ability | Flesh Hunger | 1 | in_part |  |  | M187 |
| 115 | datasheet_ability | Bound Creation | 1 | not_at_all | LT13 |  | M193 |
| 116 | datasheet_ability | Systematic Vigour | 1 | in_part |  |  | M187 |
| 117 | datasheet_ability | Cryptek Retinue | 1 | in_part | LT13 |  | M193 |
| 118 | datasheet_ability | Whirling Onslaught | 1 | whole |  |  | M187 |
| 119 | datasheet_ability | Grand Illusion | 1 | in_part |  |  | M187 |
| 120 | datasheet_ability | Drain Life | 1 | in_part |  |  | M187 |
| 121 | datasheet_ability | Matter Absorption | 1 | in_part | HL1 | M188 | M188 |
| 122 | datasheet_ability | Transdimensional Displacement | 1 | in_part | MV7 | M192 | M192 |
| 123 | datasheet_ability | C'tan Shard | 1 | not_at_all | X11 |  | M185 |
| 124 | datasheet_ability | Canoptek Swarm | 1 | whole |  |  | M187 |
| 125 | datasheet_ability | Self-destruction | 1 | in_part | SL1, RL3 | M192 | M192 |
| 126 | datasheet_ability | Chittering Swarm | 1 | in_part | CN14 | M189 | M189 |
| 127 | datasheet_ability | Tunnelling Horrors | 1 | in_part | MV8 | M192 | M192 |
| 128 | datasheet_ability | Evasion Engrams | 1 | whole |  |  | M187 |
| 129 | datasheet_ability | Relentless Combatants | 1 | whole |  |  | M187 |
| 130 | datasheet_ability | Wraith Form | 1 | in_part | MV12 | M192 | M192 |
| 131 | datasheet_ability | Malevolent Arcing | 1 | in_part |  |  | M187 |
| 132 | datasheet_ability | Damaged: 1-5 wounds remaining | 1 | whole |  |  | M187 |
| 133 | datasheet_ability | Overwhelming Obliteration | 1 | in_part |  |  | M187 |
| 134 | datasheet_ability | Hard-wired for Destruction | 1 | in_part | CN8 | M189 | M189 |
| 135 | datasheet_ability | Optimised for Slaughter | 1 | in_part |  |  | M187 |
| 136 | datasheet_ability | Damaged: 1-4 wounds remaining | 3 | whole |  |  | M187 |
| 137 | datasheet_ability | Sentinel Construct | 1 | not_at_all |  |  | M187 |
| 138 | datasheet_ability | Repair Barge | 1 | in_part | RP1, SL1 | M188, M192 | M192 |
| 139 | datasheet_ability | Invasion Beams | 1 | in_part | SL1, MV11, X12 | M192 | M192 |
| 140 | datasheet_ability | Quantum Invader | 1 | not_at_all |  |  | M187 |
| 141 | datasheet_ability | Atavistic Instigation | 1 | in_part | CH1, RL3 | M192 | M192 |
| 142 | datasheet_ability | Damaged: 1-8 wounds remaining | 1 | whole |  |  | M187 |
| 143 | datasheet_ability | Gravitic Pulse | 1 | in_part | RL1, SL1 | M192 | M192 |
| 144 | datasheet_ability | Damaged: 1-8 wounds remaining | 1 | in_part | CH2, CH3 | M189, M194 | M194 |
| 145 | datasheet_ability | Powers of the C’tan | 1 | in_part | CH3, PF1 | M194, M201 | M194 |
| 146 | datasheet_ability | Damaged: 1-7 wounds remaining | 1 | whole |  |  | M187 |
| 147 | datasheet_ability | Eternity Gate | 1 | in_part | EG1, EG2 | M190 | M190 |
| 148 | datasheet_ability | Damaged: 1-6 wounds remaining | 1 | in_part | CN11 | M189 | M189 |
| 149 | datasheet_ability | Voice of the Triarch | 1 | in_part | X4 |  | M187 |
| 150 | datasheet_ability | The Silent King (Aura) | 1 | in_part |  |  | M187 |
| 151 | wargear_ability | Deadly Demise | 1 | in_part | X3 |  | M187 |
| 152 | wargear_ability | Triarchal Menhirs | 1 | not_at_all |  |  | M187 |
| 153 | datasheet_ability | Translocation Shroud | 1 | in_part |  |  | M187 |
| 154 | datasheet_ability | Harassment Swarm (Aura) | 1 | whole |  |  | M187 |
| 155 | datasheet_ability | Weapon Sentinels | 1 | in_part | X13 |  | M185 |
| 156 | datasheet_ability | Canoptek Retinue | 1 | in_part | LT13 |  | M193 |
| 157 | datasheet_ability | Tectonic Reverberations | 1 | in_part |  |  | M187 |
| 158 | datasheet_ability | Obelisk Node Control | 1 | in_part |  |  | M187 |
| 159 | datasheet_ability | Vanguard Protocols | 1 | in_part |  |  | M187 |
| 160 | datasheet_ability | Protective Disciples | 1 | in_part |  |  | M187 |
| 161 | datasheet_ability | Infectious Murder‑madness (Aura) | 1 | in_part |  |  | M187 |
| 162 | datasheet_ability | Prophet of Destruction | 1 | in_part |  |  | M187 |
| 163 | datasheet_ability | Implacable Resistance | 1 | whole | X2 |  | M184 |
| 202 | wargear_ability | Nanoscarab Projector | 1 | not_measured | RP2 | M188 | M188 |

Row 202 was added by M181d (D-203): its form keys abilities on non-weapon wargear, the Canoptek Macrocytes' among them (the other, Accelerator Mandible, has its record in M181d).

## The datasheets that don't load (X7)

| # | Datasheet | Name | Cases | Engine | Record |
|---|---|---|---|---|---|
| X7a-1 | Convergence of Dominion | Reanimation Nodes (Aura) | X7, AU2 | M194 | M194 |
| X7a-2 | Convergence of Dominion | Ancient Cover | X7 |  | M185 |
| X7a-3 | Convergence of Dominion | Deployment | X7, LT16 |  | M193 |
| X7b-1 | Seraptek Heavy Construct | Terrifying Monstrosity | X7 |  | M185 |
| X7b-2 | Seraptek Heavy Construct | Damaged: 1-9 wounds remaining | X7 |  | M185 |
| X7c-1 | Triarch Stalker | Targeting Relay | X7 |  | M185 |

## The Triarch Abilities (PF1)

The Silent King's three abilities, BSData's "Triarch Abilities" profiles, which the fetch tool skips until Astra Militarum's M201 (PF1) reads them: rows by the hash of BSData's text, no key yet.

| # | Datasheet | Name | Cases | Engine | Record |
|---|---|---|---|---|---|
| T1 | The Silent King | Phaeron of the Stars (Aura) | PF1 | M201 | M194 |
| T2 | The Silent King | Phaeron of the Blades (Aura) | PF1 | M201 | M194 |
| T3 | The Silent King | Relentless March (Aura) | PF1 | M201 | M194 |
