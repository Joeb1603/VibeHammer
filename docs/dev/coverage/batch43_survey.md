# Batch 4.3 survey (M171, D-178)

Every rule text not applied in the twelve Space Marines catalogues at M171 (Space Marines and the eleven chapters: 587 texts, the allied units' included), and the abilities of the 11 datasheets that don't load yet (22 texts, case X7: M172 makes them load), read by hand. **Cases** are the new block cases the rule needs (legend below; none: today's blocks express it, only its record is left). **Record** is the milestone that writes its record (M171: the Crucible's, written with this survey; M172: a correction over BSData, no record). **Keys** is how many source keys share the text (one key of the Zealot text is Crucible content, out by M171's record). **Reader** is the sentence-form reader's verdict (D-157), for comparison. The same rows, with each text's hash, are `batch43_survey.json`; `D178_Survey` checks that every rule not applied in the twelve catalogues has a row. Written once by M171, not regenerated: each record milestone applies its rows.

## Totals

| Record | Rules | Keys | Need no new case |
|---|---:|---:|---:|
| M171 | 6 | 7 | 6 |
| M172 | 3 | 3 | 3 |
| M175 | 92 | 110 | 64 |
| M176 | 91 | 92 | 70 |
| M177 | 66 | 66 | 41 |
| M178 | 118 | 127 | 92 |
| M179 | 139 | 147 | 112 |
| M180 | 80 | 99 | 70 |
| M181 | 14 | 14 | 0 |
| all | 609 | 665 | 458 |

"Need no new case": no case of M173, M174, M174b or M181 (an X case is no engine work). Texts needing a case of each engine milestone (a text can need several): M173 61, M174 37, M174b 51; the long tail (M181) 14.

## The cases

| Case | Built in | Kind | What | Rules |
|---|---|---|---|---:|
| CD1 | M173 | doctrine | a Combat Doctrine active for a unit until the start of your next Command phase: selected by the army rule for every unit with it, by a unit for itself, by a stratagem or an ability for one unit (one in range, one embarked nearby), or named by the rule; one active per unit, a later one replacing it | 17 |
| CD2 | M173 | doctrine | each doctrine selected once per battle, and a rule's extra selections (one doctrine, or each, one additional time per battle) | 8 |
| CD3 | M173 | doctrine | a doctrine active in addition to any other, active at the start of each phase, or never active for a unit | 11 |
| CD4 | M173 | doctrine | the condition "if the X doctrine is active for your unit" on an effect or a grant | 15 |
| AS1 | M173 | muster | the chapters' restriction: with a chapter's detachment the army includes no ADEPTUS ASTARTES units drawn from another chapter (the builder, the checks, random rosters, the importer); Wahapedia's text where BSData's leaves it out | 14 |
| AS2 | M173 | muster | Deathwatch Allies: Deathwatch units in an army of another chapter, up to a points share, none the Warlord | 1 |
| AS3 | M173 | condition | "if your army includes a X unit" (a named datasheet in the army) | 2 |
| AS4 | M173 | muster | a selection or an attachment in the Declare Battle Formations step, and what it grants (Scouts 6", Deep Strike, Infiltrators for the units it leads) | 5 |
| PS1 | M174 | psychic | psyker and psychic levels: a PSYKER unit's psychic abilities in a battle round within its psyker level (Librarius), a psychic roll of one D6 (on a 1 battle-shocked) as the ability's gate | 9 |
| TR1 | M174 | condition | within a terrain area (the unit, or an attack's target) | 2 |
| TR2 | M174 | condition | entrenched: within a terrain area, not set up this turn, no model moved more than 3" this turn; or always (Defensive Mastery) | 5 |
| TR3 | M174 | condition | a selected terrain feature's state for a duration (identified) and units within it | 1 |
| HD1 | M174 | condition | hidden (13.09) as a condition of the unit, and attacks that don't prevent the unit from being hidden | 4 |
| TK1 | M174 | token | a token set up at the start of the battle (Teleport Homer), and Rapid Ingress at -1CP with the unit set up within 3" of it | 3 |
| OB1 | M174 | objective | an objective's state from a rule (snared: a roll when an enemy unit ends a move in range) and an objective selected by a condition (none in range, once yours) | 2 |
| CN1 | M174 | condition | the attack's S less than or equal to the target's T, or the target's T greater than it | 1 |
| CN2 | M174 | condition | this turn's or phase's events: made a Normal move, Remained Stationary, destroyed an enemy model | 3 |
| CN3 | M174 | condition | small counts and comparisons: +A per enemy unit within 6" up to a cap; engaged with a unit of T at least this unit's; a TARGET equipped with weapons of an ability; +D3" M; up to D3 units | 5 |
| SV1 | M174 | save | an invulnerable save against an attack filter (Psychic Attacks, a DAEMON attacker) | 1 |
| DU1 | M174 | duration | until the end of your opponent's next Movement phase | 1 |
| TG1 | M174 | trigger | an enemy unit selects charge targets (a window, the targets as the subject) | 1 |
| MV1 | M174b | move | a surge move toward the closest objective instead of a surge target | 1 |
| MV2 | M174b | move | a rule's move that must end within range of an objective | 1 |
| MV3 | M174b | move | MOBILE granted (24.35) to a unit that isn't a Super-Heavy Walker | 7 |
| MV4 | M174b | move | the objective consolidation mode regardless of the move's Before Moving restrictions | 1 |
| MV5 | M174b | move | a unit that cannot make a Fall Back move | 1 |
| TP1 | M174b | transport | embarking and disembarking by a rule: a disembark move (assault or shock) after the transport's Normal or Advance move or its set-up, set up within the set-up distance, embarking at the end of the Fight phase or when charged; Drop Pod Assault | 7 |
| TP2 | M174b | transport | transport data: a model taking 0 or 2 spaces, a Leader embarking where its bodyguard can, a TARGET with a unit embarked, an embarked unit's rule measured from its transport, no embarking once set up | 6 |
| AC1 | M174b | action | action eligibility (16.01): an Advance or Fall Back move, engaged or battle-shocked not preventing a start, and starting one not preventing shooting | 6 |
| AT1 | M174b | attach | a bodyguard list widened by the bodyguard's own rule ("can be attached to this unit instead") | 1 |
| WA1 | M174b | weapon | weapon abilities removed ([HEAVY], [BLAST]) or granted where the record can't yet ([BLAST], [CLEAVE X]), and [RAPID FIRE] at the weapon's full range | 5 |
| WA2 | M174b | weapon | an effect on some weapons: by name and "other" weapons, by ability ([MELTA], [TORRENT]), with S or AP modifiers | 3 |
| WA3 | M174b | weapon | a Range modifier (+6") | 3 |
| WA4 | M174b | weapon | a weapon added to the bearer by an enhancement | 1 |
| WA5 | M174b | weapon | a successful wound roll scoring a Critical Wound | 1 |
| RR1 | M174b | reroll | a re-roll of a random A, of hazard rolls, of wound rolls of 1 and 2; a hazard roll modifier | 3 |
| ST1 | M174b | stratagem | a unit that cannot be targeted by a stratagem (a named one, or the controlling player's) | 2 |
| ST2 | M174b | stratagem | a rule's shooting in the opponent's Shooting phase (snap or normal), and a core stratagem's range changed | 2 |
| LT1 | M181 | long tail | embarking in the opponent's Charge phase when charged, the charging unit selecting new charge targets (Combat Embarkation) | 2 |
| LT2 | M181 | long tail | a destroyed model's rule on the enemy unit that fought, with a roll table and a bonus if engaged with the WARLORD (Death Vision of Sanguinius) | 1 |
| LT3 | M181 | long tail | an ingress move at the end of the opponent's Charge phase set up engaged with a unit that charged (Miraculous Saviour) | 1 |
| LT4 | M181 | long tail | two abilities selected from a list each Command phase, the list from Wahapedia (Primarch of the First Legion) | 1 |
| LT5 | M181 | long tail | another rule's scope widened for a duration (Howling Onslaught: MONSTER and VEHICLE units benefit from Master of Wolves) | 1 |
| LT6 | M181 | long tail | a unit split into two in the Declare Battle Formations step (Old Greymanes, Let Loose the Wolves) | 2 |
| LT7 | M181 | long tail | a Leader ability replaced by Support when a named unit is in the army (Captain of the Honour Guard) | 1 |
| LT8 | M181 | long tail | Assigned Agents' DEDICATED TRANSPORT clause (the caps are BSData's category limits, D-154) | 1 |
| LT9 | M181 | long tail | a Fall Back of up to D6" at the end of the Fight phase, and into Strategic Reserves at the end of the opponent's turn with an ingress move forced (Acrobatic Escape) | 1 |
| LT10 | M181 | long tail | until the unit has shot: enemy units lose Lone Operative and hidden ones have +15" detection range (Dead-shot) | 1 |
| LT11 | M181 | long tail | a trigger on the opponent gaining CP from an ability (Spy Network) | 1 |
| LT12 | M181 | long tail | cover and an invulnerable save from a model that blocks the attacking unit's view (Selfless Protector) | 1 |
| X1 | faction | not in play | every effect needs another army faction (IMPERIAL KNIGHTS): a "not_in_play" record (D-173) by the record milestone | 1 |
| X2 | M171 | out | Crucible (ruling 4): a "not_in_play": {"crucible": true} record, written by M171 | 6 |
| X3 | faction | inventory | already played: a Transport capacity M111's block reads, a core ability's definition, a Warlord bar BSData's hidden Warlord entry carries, a cap BSData's category limits count (D-154); the record milestone marks it applied | 18 |
| X4 | faction | source | what BSData's text leaves out, from docs/wahapedia/ keyed by BSData's entry (ruling 2): the Chief Librarians' psychic abilities, the Lion's Primarch abilities, the Imperium's Sword's weapon, two chapters' restrictions | 5 |
| X5 | M172 | data | a stale link BSData keeps that the app dropped (v9.63, 2026-09-30): M172's sourced correction drops it (ruling 1) | 2 |
| X6 | M172 | data | a core ability's X BSData leaves out, corrected from Wahapedia (Lemartes' Feel No Pain 6+, ruling 3) | 1 |
| X7 | M172 | load | the datasheet doesn't load yet: read from its file, its hash the text's, the reader not run; M172 makes it load | 22 |
| X8 | M172 | data | a datasheet's own ability whose name begins with a core ability's (Leader of Astartes) is typed as an unreadable core ability (D-105): M172 reads it as the datasheet's own, then its record milestone writes the record | 1 |

## Space Marines (every catalogue)

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 1 | army rule |  | Assault Ramp | 1 | not measured | TP1 X7 | M178 |
| 2 | army rule |  | Combat Doctrines | 1 | in part | CD1 CD2 | M178 |
| 3 | army rule |  | Crucible | 1 | not at all | X2 | M171 |
| 4 | army rule |  | Damaged: 1-8 wounds remaining | 1 | not measured | X7 | M178 |
| 5 | army rule |  | Death to the Alien | 1 | in part | none | M178 |
| 6 | army rule |  | Demi-company Commander | 1 | in part | CD1 | M178 |
| 7 | army rule |  | Finest Hour | 1 | whole | none | M178 |
| 8 | army rule |  | Librarian (Psyker Level 1) | 1 | not at all | PS1 | M178 |
| 9 | army rule |  | Librarius | 1 | not at all | PS1 | M178 |
| 10 | army rule |  | Litany of Hate | 1 | whole | none | M178 |
| 11 | army rule |  | Psychic Hood | 1 | in part | none | M178 |
| 12 | army rule |  | Raise the Banner | 2 | in part | none | M178 |
| 13 | army rule |  | Spiritual Leader | 1 | in part | none | M178 |
| 14 | army rule |  | Strategic Acumen | 1 | in part | CD1 | M178 |
| 15 | army rule |  | Tactical Precision | 1 | not at all | none | M178 |
| 16 | army rule |  | Teleport Homer | 1 | in part | TK1 | M178 |
| 17 | army rule |  | Templar Vows | 1 | in part | X5 | M172 |
| 18 | army rule |  | Transhuman Strategist | 1 | in part | none | M178 |
| 19 | datasheet ability |  | *Invulnerable Save | 1 | not at all | none | M178 |
| 20 | datasheet ability |  | [Psychic Abilities] - Force Dome (Psychic Level 1) | 1 | in part | PS1 | M178 |
| 21 | datasheet ability |  | [Psychic Abilities] - Might of Heroes (Psychic Level 1) | 1 | in part | PS1 | M178 |
| 22 | datasheet ability |  | [Psychic Abilities] - Shrouding (Psychic Level 1) | 1 | in part | PS1 | M178 |
| 23 | datasheet ability |  | [Psychic Abilities] - Soul Sight (Psychic Level 1) | 1 | in part | PS1 | M178 |
| 24 | datasheet ability |  | [Psychic Abilities] - Thunderous Force (Psychic Level 1) | 1 | in part | PS1 WA3 | M178 |
| 25 | datasheet ability |  | [Psychic Abilities] - Veil of Time (Psychic Level 1) | 1 | in part | PS1 | M178 |
| 26 | datasheet ability |  | Aerial Assault | 1 | not measured | X7 | M178 |
| 27 | datasheet ability |  | Angel's Wrath | 1 | in part | none | M178 |
| 28 | datasheet ability |  | Aqullon Optics | 1 | in part | none | M178 |
| 29 | datasheet ability |  | Ballistus Strike | 1 | in part | none | M178 |
| 30 | datasheet ability |  | Blackstar Cluster Launcher | 2 | in part | none | M178 |
| 31 | datasheet ability |  | Bladeguard | 1 | in part | none | M178 |
| 32 | datasheet ability |  | Blessing of the Omnissiah | 1 | in part | none | M178 |
| 33 | datasheet ability |  | Bolter Discipline | 1 | in part | none | M178 |
| 34 | datasheet ability |  | Brutalis Charge | 1 | in part | none | M178 |
| 35 | datasheet ability |  | Catechism of Fire | 1 | in part | none | M178 |
| 36 | datasheet ability |  | Chameleoline Cloaks | 1 | not at all | none | M178 |
| 37 | datasheet ability |  | Close-quarters Firepower | 1 | in part | none | M178 |
| 38 | datasheet ability |  | Combat Embarkation | 1 | in part | LT1 | M181 |
| 39 | datasheet ability |  | Command Squad | 1 | in part | none | M178 |
| 40 | datasheet ability |  | Damaged: 1-10 wounds remaining | 1 | not measured | X7 | M178 |
| 41 | datasheet ability |  | Damaged: 1-5 Wounds Remaining | 1 | whole | none | M178 |
| 42 | datasheet ability |  | Deeds of Legend | 1 | in part | none | M178 |
| 43 | datasheet ability |  | Deployment Complete | 1 | not measured | TP2 X7 | M178 |
| 44 | datasheet ability |  | Divinator-class Auspexes | 1 | in part | none | M178 |
| 45 | datasheet ability |  | Driven from Cover | 1 | in part | none | M178 |
| 46 | datasheet ability |  | Drop Pod Assault | 1 | not measured | TP1 X7 | M178 |
| 47 | datasheet ability |  | Duty Eternal | 3 | in part | none | M178 |
| 48 | datasheet ability |  | Evade and Survive | 1 | in part | none | M178 |
| 49 | datasheet ability |  | Executioner | 1 | in part | none | M178 |
| 50 | datasheet ability |  | Exemplar Warrior | 1 | in part | X2 | M171 |
| 51 | datasheet ability |  | Exhortation of Rage | 1 | in part | none | M178 |
| 52 | datasheet ability |  | Fearsome Assault | 1 | in part | none | M178 |
| 53 | datasheet ability |  | Flexible Asset | 1 | not at all | AC1 | M178 |
| 54 | datasheet ability |  | Fortis Doctrines | 1 | in part | none | M178 |
| 55 | datasheet ability |  | Forward Assault Warsuit | 1 | in part | none | M178 |
| 56 | datasheet ability |  | Full-throttle Assault | 1 | in part | WA2 | M178 |
| 57 | datasheet ability |  | Fury of the First | 1 | in part | none | M178 |
| 58 | datasheet ability |  | Fury of the Machine Spirit | 1 | not measured | X7 | M178 |
| 59 | datasheet ability |  | Hailstrike | 1 | in part | none | M178 |
| 60 | datasheet ability |  | Hammer of Wrath | 1 | in part | none | M178 |
| 61 | datasheet ability |  | Hammerstrike | 1 | in part | TR1 | M178 |
| 62 | datasheet ability |  | Haywire Mine | 1 | in part | none | M178 |
| 63 | datasheet ability |  | Honour of the Company | 1 | not at all | none | M178 |
| 64 | datasheet ability |  | Indomitor Doctrines | 1 | in part | none | M178 |
| 65 | datasheet ability |  | Into the Fray | 1 | not measured | WA1 X7 | M178 |
| 66 | datasheet ability |  | Meteoric Descent | 1 | in part | none | M178 |
| 67 | datasheet ability |  | Narthecium | 2 | whole | none | M178 |
| 68 | datasheet ability |  | Never Shall the Standard Fall | 1 | in part | none | M178 |
| 69 | datasheet ability |  | Omni-scramblers | 1 | in part | none | M178 |
| 70 | datasheet ability |  | Overlapping Detonations | 1 | in part | WA1 | M178 |
| 71 | datasheet ability |  | Parabolic Jetleap | 2 | in part | none | M178 |
| 72 | datasheet ability |  | Power of the Machine Spirit | 1 | not measured | X7 | M178 |
| 73 | datasheet ability |  | Priority Target Acquisition | 1 | in part | none | M178 |
| 74 | datasheet ability |  | Priority Target Identified | 1 | in part | TR3 | M178 |
| 75 | datasheet ability |  | Purgation Run | 1 | in part | none | M178 |
| 76 | datasheet ability |  | Purgatus Quarry | 1 | in part | none | M178 |
| 77 | datasheet ability |  | Purgatus Quarry | 1 | in part | none | M178 |
| 78 | datasheet ability |  | Rapid Disembarkation | 1 | in part | TP1 | M178 |
| 79 | datasheet ability |  | Reaping Tally | 1 | in part | none | M178 |
| 80 | datasheet ability |  | Refuse to Yield | 1 | whole | none | M178 |
| 81 | datasheet ability |  | Rites of Thermal Appeasement | 1 | in part | RR1 | M178 |
| 82 | datasheet ability |  | Sentinel Protocols | 1 | in part | none | M178 |
| 83 | datasheet ability |  | Shattered Defences | 1 | in part | none | M178 |
| 84 | datasheet ability |  | Special-issue Optics and Ammunition | 1 | in part | none | M178 |
| 85 | datasheet ability |  | Sternguard Focus | 1 | in part | none | M178 |
| 86 | datasheet ability |  | Strategic Acumen | 1 | in part | CD1 | M178 |
| 87 | datasheet ability |  | Strategic Knowledge | 1 | in part | none | M178 |
| 88 | datasheet ability |  | Suppression Fire | 1 | not measured | X7 | M178 |
| 89 | datasheet ability |  | Tactical Fluidity | 1 | in part | none | M178 |
| 90 | datasheet ability |  | Tactical Instinct | 2 | whole | none | M178 |
| 91 | datasheet ability |  | Tactical Mainstay | 1 | not at all | AC1 | M178 |
| 92 | datasheet ability |  | Talonstrike Doctrines | 1 | in part | none | M178 |
| 93 | datasheet ability |  | Targeted Intercession | 1 | in part | none | M178 |
| 94 | datasheet ability |  | Targeter Optics | 1 | in part | none | M178 |
| 95 | datasheet ability |  | Techmarine | 2 | in part | none | M178 |
| 96 | datasheet ability |  | Teleport Homer | 1 | in part | TK1 | M178 |
| 97 | datasheet ability |  | Tempormortis | 1 | whole | none | M178 |
| 98 | datasheet ability |  | Terminatus Assault | 1 | in part | none | M178 |
| 99 | datasheet ability |  | Terminatus Assault | 1 | in part | none | M178 |
| 100 | datasheet ability |  | Terror Troops (Aura) | 1 | in part | none | M178 |
| 101 | datasheet ability |  | Thunderstrike | 1 | in part | none | M178 |
| 102 | datasheet ability |  | Total Obliteration | 1 | in part | none | M178 |
| 103 | datasheet ability |  | Transport | 1 | not measured | X3 X7 | M178 |
| 104 | datasheet ability |  | Transport | 2 | not measured | X3 X7 | M178 |
| 105 | datasheet ability |  | Transport | 1 | whole | X3 | M178 |
| 106 | datasheet ability |  | Transport | 1 | not measured | X3 X7 | M178 |
| 107 | datasheet ability |  | Transport | 1 | whole | X3 | M178 |
| 108 | datasheet ability |  | Transport | 1 | whole | X3 | M178 |
| 109 | datasheet ability |  | Transport | 1 | whole | X3 | M178 |
| 110 | datasheet ability |  | Unstoppable Champion | 1 | in part | none | M178 |
| 111 | datasheet ability |  | Unstoppable Champion | 1 | in part | none | M178 |
| 112 | datasheet ability |  | Unstoppable Valour | 1 | whole | none | M178 |
| 113 | datasheet ability |  | Unyielding in the Face of the Foe | 1 | in part | none | M178 |
| 114 | datasheet ability |  | Vanguard Assault | 1 | whole | none | M178 |
| 115 | datasheet ability |  | Veil of Time (Psychic) | 1 | whole | X2 | M171 |
| 116 | datasheet ability |  | Veiling Smoke | 1 | in part | none | M178 |
| 117 | datasheet ability |  | Vivispectral Analysis Targeting | 1 | not at all | none | M178 |
| 118 | datasheet ability |  | Watch Master | 1 | in part | none | M178 |
| 119 | datasheet ability |  | Watch Master | 1 | in part | none | M178 |
| 120 | datasheet ability |  | Wisdom of the Ancients [Aura] | 1 | in part | X2 | M171 |
| 121 | datasheet ability |  | Wrath of the Machine Spirit | 1 | not measured | X7 | M178 |
| 122 | datasheet ability |  | Zealous Fortitude | 1 | in part | none | M178 |
| 123 | detachment rule | Assault Brethren | Assault Mastery | 1 | in part | CD2 | M175 |
| 124 | detachment rule | Deathwatch Support | Mission Tactics | 1 | in part | CD4 AS2 | M175 |
| 125 | detachment rule | Devastator Brethren | Devastator Mastery | 1 | in part | CD2 | M175 |
| 126 | detachment rule | Gauntlet Task Force | Combined Deployment | 1 | in part | none | M175 |
| 127 | detachment rule | Gladius Task Force | Codex Discipline | 1 | in part | CD2 | M175 |
| 128 | detachment rule | Gravis Linebreaker Force | Walking Fortress | 1 | in part | WA1 CN2 | M175 |
| 129 | detachment rule | Gravis Siege Force | Indomitable Defence | 1 | in part | none | M175 |
| 130 | detachment rule | Ironclad Champions | Enduring Vengeance | 1 | in part | none | M175 |
| 131 | detachment rule | Ironstorm Spearhead | Ironstorm Auto-Targeters | 1 | in part | none | M175 |
| 132 | detachment rule | Phobos Shadow Force | Shadow Masters | 1 | in part | HD1 | M175 |
| 133 | detachment rule | Phobos Shock Force | Vanguard Ambushers | 1 | in part | HD1 | M175 |
| 134 | detachment rule | Stormlance Task Force | Lightning-Fast Strike | 1 | not at all | none | M175 |
| 135 | detachment rule | Tactical Brethren | Tactical Mastery | 1 | in part | CD2 | M175 |
| 136 | detachment rule | Tacticus Attack Force | Wrath of the Chapter | 1 | in part | none | M175 |
| 137 | detachment rule | Tacticus Firestorm Force | Codex Fire-Patterns | 1 | not at all | WA1 | M175 |
| 138 | detachment rule | Terminator Storm Force | Death Blow | 1 | in part | none | M175 |
| 139 | enhancement | Assault Brethren | Furious Assault (Upgrade) | 1 | not at all | none | M175 |
| 140 | enhancement | Assault Brethren | Imperium's Sword | 4 | not measured | WA4 X4 | M175 |
| 141 | enhancement | Deathwatch Support | Beacon Angelis | 1 | in part | none | M175 |
| 142 | enhancement | Devastator Brethren | Honour of Vigilance | 1 | in part | CD4 | M175 |
| 143 | enhancement | Devastator Brethren | Master-Forged Firearms | 1 | in part | none | M175 |
| 144 | enhancement | Gauntlet Task Force | Damocles-Class Uplink | 1 | in part | CD1 TP2 | M175 |
| 145 | enhancement | Gauntlet Task Force | Linebreaker Onslaught | 1 | in part | none | M175 |
| 146 | enhancement | Gladius Task Force | Adept of the Codex | 2 | not at all | CD3 | M175 |
| 147 | enhancement | Gladius Task Force | Artificer Armour | 1 | in part | none | M175 |
| 148 | enhancement | Gladius Task Force | Laurels of Triumph | 1 | in part | CD4 | M175 |
| 149 | enhancement | Gladius Task Force | Standard of the Emperor Ascendant | 1 | in part | none | M175 |
| 150 | enhancement | Gravis Linebreaker Force | Indefatigable Fortitude | 1 | in part | none | M175 |
| 151 | enhancement | Gravis Linebreaker Force | Relentless Advance | 1 | in part | none | M175 |
| 152 | enhancement | Gravis Siege Force | Immovable Conquerors (Upgrade) | 1 | not at all | none | M175 |
| 153 | enhancement | Gravis Siege Force | Narthecis Gauntlet | 1 | whole | none | M175 |
| 154 | enhancement | Ironclad Champions | Artificer Sarcophagus (Upgrade) | 1 | whole | none | M175 |
| 155 | enhancement | Ironclad Champions | Venerable Champion (Aura) (Upgrade) | 1 | in part | none | M175 |
| 156 | enhancement | Ironstorm Spearhead | Gunnery Honours (Upgrade) | 1 | in part | none | M175 |
| 157 | enhancement | Ironstorm Spearhead | Redoubtable Machine Spirit (Upgrade) | 1 | in part | none | M175 |
| 158 | enhancement | Phobos Shadow Force | Execute and Redeploy | 1 | in part | none | M175 |
| 159 | enhancement | Phobos Shock Force | Seal of Shrouding | 1 | not at all | none | M175 |
| 160 | enhancement | Stormlance Task Force | Auspex Triangulation Shrines (Upgrade) | 1 | in part | none | M175 |
| 161 | enhancement | Stormlance Task Force | Supercharged Engines (Upgrade) | 1 | in part | none | M175 |
| 162 | enhancement | Tactical Brethren | Laurels of Vigilance | 1 | in part | none | M175 |
| 163 | enhancement | Tacticus Attack Force | Martial Paragon | 1 | in part | none | M175 |
| 164 | enhancement | Tacticus Attack Force | Spearpoint War Leader | 1 | whole | none | M175 |
| 165 | enhancement | Tacticus Firestorm Force | Cyber Familiar | 1 | whole | none | M175 |
| 166 | enhancement | Tacticus Firestorm Force | Tempered in Battle (Aura) | 1 | whole | none | M175 |
| 167 | enhancement | Terminator Storm Force | Champion of the First Company | 1 | whole | none | M175 |
| 168 | enhancement | Terminator Storm Force | Corporeum Reliquary | 1 | not at all | none | M175 |
| 169 | stratagem | Assault Brethren | DUTY IN DEATH | 1 | in part | CD4 | M175 |
| 170 | stratagem | Assault Brethren | GENE-WROUGHT MIGHT | 1 | in part | CD4 | M175 |
| 171 | stratagem | Deathwatch Support | BLACKSTAR EXTRACTION | 1 | in part | none | M175 |
| 172 | stratagem | Deathwatch Support | DRAGONFIRE ROUNDS | 2 | in part | none | M175 |
| 173 | stratagem | Deathwatch Support | HELLFIRE ROUNDS | 2 | in part | none | M175 |
| 174 | stratagem | Deathwatch Support | KRAKEN ROUNDS | 1 | in part | WA3 | M175 |
| 175 | stratagem | Devastator Brethren | HAIL OF VENGEANCE | 1 | whole | none | M175 |
| 176 | stratagem | Devastator Brethren | STORM OF FIRE | 1 | in part | CD4 | M175 |
| 177 | stratagem | Gauntlet Task Force | AGGRESSIVE DISEMBARKATION | 1 | in part | TP1 | M175 |
| 178 | stratagem | Gauntlet Task Force | DUTY IS NEVER DONE | 1 | in part | TP1 | M175 |
| 179 | stratagem | Gauntlet Task Force | STORM AND SECURE | 1 | in part | TP2 | M175 |
| 180 | stratagem | Gladius Task Force | A WORTHY DEATH | 1 | in part | none | M175 |
| 181 | stratagem | Gladius Task Force | ADAPTIVE STRATEGY | 3 | whole | CD1 | M175 |
| 182 | stratagem | Gladius Task Force | ARMOUR OF CONTEMPT | 6 | in part | none | M175 |
| 183 | stratagem | Gladius Task Force | MIGHT OF ANGELS | 2 | whole | none | M175 |
| 184 | stratagem | Gladius Task Force | RESPONSIVE TACTICS | 1 | in part | none | M175 |
| 185 | stratagem | Gladius Task Force | STORM OF DEVASTATION | 2 | whole | none | M175 |
| 186 | stratagem | Gravis Linebreaker Force | ANNIHILATING FORCE | 2 | in part | none | M175 |
| 187 | stratagem | Gravis Linebreaker Force | ARMOURED IMPACT | 1 | in part | none | M175 |
| 188 | stratagem | Gravis Linebreaker Force | PURGATION PUSH | 1 | in part | MV2 | M175 |
| 189 | stratagem | Gravis Siege Force | STAND UNYIELDING | 1 | in part | none | M175 |
| 190 | stratagem | Gravis Siege Force | SUPPRESSION VOLLEYS | 1 | in part | none | M175 |
| 191 | stratagem | Ironclad Champions | ADAMANTINE TERROR | 1 | in part | none | M175 |
| 192 | stratagem | Ironclad Champions | MERCY IS WEAKNESS | 1 | in part | none | M175 |
| 193 | stratagem | Ironclad Champions | UPSTOPPABLE ADVANCE | 1 | in part | MV3 | M175 |
| 194 | stratagem | Ironstorm Spearhead | HEADHUNTER DOCTRINE | 1 | in part | none | M175 |
| 195 | stratagem | Ironstorm Spearhead | LAYERED CERAMITE | 1 | in part | none | M175 |
| 196 | stratagem | Ironstorm Spearhead | MIGHT OF THE MACHINE SPIRIT | 1 | in part | none | M175 |
| 197 | stratagem | Phobos Shadow Force | MORTIS SNARES | 1 | in part | OB1 | M175 |
| 198 | stratagem | Phobos Shadow Force | STRIKE FROM THE SHADOWS | 2 | in part | HD1 | M175 |
| 199 | stratagem | Phobos Shadow Force | TACTICAL WITHDRAWAL | 1 | in part | none | M175 |
| 200 | stratagem | Phobos Shock Force | TRANSHUMAN REACTIONS | 1 | in part | CD4 | M175 |
| 201 | stratagem | Phobos Shock Force | UMBRAL EVASION | 1 | in part | none | M175 |
| 202 | stratagem | Stormlance Task Force | HURTLING TARGETS | 1 | in part | none | M175 |
| 203 | stratagem | Stormlance Task Force | SUDDEN ONSLAUGHT | 1 | in part | none | M175 |
| 204 | stratagem | Stormlance Task Force | WIND-SWIFT EVASION | 1 | in part | none | M175 |
| 205 | stratagem | Tactical Brethren | DOMINATION FIRE | 1 | in part | none | M175 |
| 206 | stratagem | Tactical Brethren | MASTERFUL TACTICS | 1 | in part | CD4 | M175 |
| 207 | stratagem | Tacticus Attack Force | RELENTLESS ASSAULT | 2 | in part | none | M175 |
| 208 | stratagem | Tacticus Attack Force | TACTICAL FOCUS | 1 | in part | none | M175 |
| 209 | stratagem | Tacticus Attack Force | TRANSHUMAN SWIFTNESS | 1 | in part | none | M175 |
| 210 | stratagem | Tacticus Firestorm Force | FOR THE EMPEROR! | 1 | in part | none | M175 |
| 211 | stratagem | Tacticus Firestorm Force | POINT-BLANK BRUTALITY | 1 | in part | none | M175 |
| 212 | stratagem | Terminator Storm Force | GUNSHIP EXTRACTION | 1 | in part | none | M175 |
| 213 | stratagem | Terminator Storm Force | MERCILESS VETERANS | 1 | whole | none | M175 |
| 214 | stratagem | Terminator Storm Force | TACTICAL DREADNOUGHT FORTITUDE | 1 | in part | none | M175 |
| 215 | wargear ability |  | Aggressive Reconnaissance | 1 | not measured | X7 | M178 |
| 216 | wargear ability |  | Thunderhawk Cluster Bombs | 1 | not measured | X7 | M178 |

## Black Templars

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 217 | army rule |  | Attached Unit | 1 | not at all | X5 | M172 |
| 218 | datasheet ability |  | Aquilon Optics | 1 | in part | none | M179 |
| 219 | datasheet ability |  | Armour of Faith | 1 | whole | none | M179 |
| 220 | datasheet ability |  | Chosen of the Emperor | 1 | whole | X3 | M179 |
| 221 | datasheet ability |  | Combat Embarkation | 1 | in part | LT1 | M181 |
| 222 | datasheet ability |  | Condemnatory Annihilation | 1 | not at all | none | M179 |
| 223 | datasheet ability |  | Crusade of Wrath | 1 | whole | none | M179 |
| 224 | datasheet ability |  | Executioner | 1 | in part | none | M179 |
| 225 | datasheet ability |  | Exploit Their Cowardice | 1 | in part | none | M179 |
| 226 | datasheet ability |  | Faithful Cenobytes | 1 | not at all | TP2 | M179 |
| 227 | datasheet ability |  | High Marshal | 1 | in part | none | M179 |
| 228 | datasheet ability |  | Inspirational Exemplar | 1 | in part | none | M179 |
| 229 | datasheet ability |  | Martial Honour | 1 | in part | none | M179 |
| 230 | datasheet ability |  | Pious Fervour | 1 | in part | CN3 | M179 |
| 231 | datasheet ability |  | Priority Target Acquisition | 1 | in part | none | M179 |
| 232 | datasheet ability |  | Rapid Disembarkation | 1 | in part | TP1 | M179 |
| 233 | datasheet ability |  | Reaping Tally | 1 | in part | none | M179 |
| 234 | datasheet ability |  | Remorseless Persecution | 1 | in part | none | M179 |
| 235 | datasheet ability |  | Righteous Zeal | 1 | in part | none | M179 |
| 236 | datasheet ability |  | Temple Relics | 1 | in part | none | M179 |
| 237 | datasheet ability |  | Vehement Aggression | 1 | in part | none | M179 |
| 238 | datasheet ability |  | Vengeful Exhortation | 1 | in part | none | M179 |
| 239 | detachment rule | Fist of the God-Emperor | New Rule | 1 | in part | MV1 AS1 | M176 |
| 240 | detachment rule | Marshal's Household | Faith-Fuelled Resolve | 1 | in part | AS1 | M176 |
| 241 | detachment rule | Vow-Sworn Crusaders | Templar Vows | 1 | in part | CN1 AC1 AS1 X4 | M176 |
| 242 | enhancement | Fist of the God-Emperor | Oathbound Exemplar | 1 | not at all | AC1 | M176 |
| 243 | enhancement | Fist of the God-Emperor | Righteous Fervour (Upgrade) | 1 | in part | none | M176 |
| 244 | enhancement | Marshal's Household | Fervent Exemplars (Upgrade) | 1 | in part | none | M176 |
| 245 | enhancement | Marshal's Household | Inheritors of Sigismund (Upgrade) | 1 | whole | none | M176 |
| 246 | enhancement | Vow-Sworn Crusaders | Augury Servo-host | 1 | whole | none | M176 |
| 247 | enhancement | Vow-Sworn Crusaders | Consecrating Aura | 1 | not at all | none | M176 |
| 248 | enhancement | Vow-Sworn Crusaders | Incendiary Animus | 1 | whole | none | M176 |
| 249 | enhancement | Vow-Sworn Crusaders | Zealous Vanguard | 1 | whole | none | M176 |
| 250 | stratagem | Fist of the God-Emperor | ANGELS DEFIANT | 1 | in part | none | M176 |
| 251 | stratagem | Fist of the God-Emperor | AVOWED DESTRUCTION | 1 | in part | none | M176 |
| 252 | stratagem | Fist of the God-Emperor | DOCTRINAL FLEXIBILITY | 1 | whole | CD1 | M176 |
| 253 | stratagem | Marshal's Household | BLADE OF DETESTATION | 1 | in part | none | M176 |
| 254 | stratagem | Marshal's Household | SLAYERS OF ABOMINATIONS | 1 | in part | none | M176 |
| 255 | stratagem | Marshal's Household | UNSPARING EXECUTION | 1 | in part | none | M176 |
| 256 | stratagem | Vow-Sworn Crusaders | DEVOUT PUSH | 1 | in part | none | M176 |
| 257 | stratagem | Vow-Sworn Crusaders | DREAD CRUSADERS | 1 | in part | TG1 | M176 |
| 258 | stratagem | Vow-Sworn Crusaders | FOR THE EMPEROR'S HONOUR! | 1 | whole | none | M176 |
| 259 | stratagem | Vow-Sworn Crusaders | HERESY BEGETS RETRIBUTION | 1 | in part | none | M176 |
| 260 | stratagem | Vow-Sworn Crusaders | PIOUS ENMITY | 1 | in part | none | M176 |
| 261 | stratagem | Vow-Sworn Crusaders | SPOOR OF THE UNHOLY | 1 | in part | none | M176 |

## Blood Angels

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 262 | army rule |  | Black Rage | 1 | in part | MV5 | M179 |
| 263 | army rule |  | Death Vision of Sanguinius | 1 | in part | LT2 | M181 |
| 264 | core ability |  | Feel No Pain | 1 | not measured | X6 | M172 |
| 265 | datasheet ability |  | An Honourable Death in Combat | 1 | in part | none | M179 |
| 266 | datasheet ability |  | Angelic Visage | 1 | in part | none | M179 |
| 267 | datasheet ability |  | Aura of Fervour | 1 | whole | none | M179 |
| 268 | datasheet ability |  | Blood Chalice | 1 | whole | none | M179 |
| 269 | datasheet ability |  | Death Mask of Sanguinius | 1 | in part | none | M179 |
| 270 | datasheet ability |  | Driven by Fury | 1 | in part | none | M179 |
| 271 | datasheet ability |  | Forlorn Hero | 1 | whole | none | M179 |
| 272 | datasheet ability |  | Fury Unbound | 1 | whole | none | M179 |
| 273 | datasheet ability |  | Guardian of the Lost | 1 | whole | none | M179 |
| 274 | datasheet ability |  | Heirs of Azkaellon | 1 | in part | none | M179 |
| 275 | datasheet ability |  | Lord Regent of the Imperium Nihilus | 1 | not at all | CD3 | M179 |
| 276 | datasheet ability |  | Lost to Fury | 1 | whole | none | M179 |
| 277 | datasheet ability |  | Mass of Doom | 1 | in part | none | M179 |
| 278 | datasheet ability |  | Miraculous Savior | 1 | in part | LT3 | M181 |
| 279 | datasheet ability |  | Narthecium | 1 | whole | none | M179 |
| 280 | datasheet ability |  | Overcharged Engines | 1 | not measured | X7 | M179 |
| 281 | datasheet ability |  | Redeemer of the Lost | 1 | in part | CN3 | M179 |
| 282 | detachment rule | Angelic Inheritors | Legacy of the Angel | 1 | in part | AS1 | M176 |
| 283 | detachment rule | Encarmine Speartip | Wrath of Angels | 1 | not at all | CD3 AS1 | M176 |
| 284 | detachment rule | Wrath of the Doomed | Sanguinius' Fury | 1 | in part | CD3 AS1 | M176 |
| 285 | enhancement | Angelic Inheritors | Blazing Icon | 1 | not at all | none | M176 |
| 286 | enhancement | Angelic Inheritors | Ordained Sacrifice | 1 | in part | none | M176 |
| 287 | enhancement | Angelic Inheritors | Prescient Flash | 1 | whole | none | M176 |
| 288 | enhancement | Angelic Inheritors | Unto Death | 1 | in part | none | M176 |
| 289 | enhancement | Encarmine Speartip | Angelic Executioner | 1 | in part | none | M176 |
| 290 | enhancement | Encarmine Speartip | Shadow of Abomination | 1 | whole | none | M176 |
| 291 | enhancement | Wrath of the Doomed | Instinctive Interception | 1 | in part | none | M176 |
| 292 | enhancement | Wrath of the Doomed | On the Archtraitor's Bridge | 1 | whole | none | M176 |
| 293 | stratagem | Angelic Inheritors | FOCUSED FURY | 1 | in part | none | M176 |
| 294 | stratagem | Angelic Inheritors | IN THE SHADOW OF GREAT WINGS | 1 | in part | none | M176 |
| 295 | stratagem | Angelic Inheritors | INSTANT OF GRACE | 1 | in part | none | M176 |
| 296 | stratagem | Angelic Inheritors | MEASURED STRATEGIST | 1 | whole | CD1 | M176 |
| 297 | stratagem | Angelic Inheritors | STRIKE NOW FOR GLORY | 1 | in part | none | M176 |
| 298 | stratagem | Angelic Inheritors | UNTO THE BURNING SKIES | 1 | in part | none | M176 |
| 299 | stratagem | Encarmine Speartip | BLINDING BLURS OF VENGEANCE | 1 | in part | none | M176 |
| 300 | stratagem | Encarmine Speartip | INEXORABLE VALOUR | 1 | in part | none | M176 |
| 301 | stratagem | Encarmine Speartip | JUDGEMENT OF THE GOLDEN HOST | 1 | in part | none | M176 |
| 302 | stratagem | Wrath of the Doomed | DEATH BEGETS VENGEANCE | 1 | in part | none | M176 |
| 303 | stratagem | Wrath of the Doomed | NO BARRIER TO RETRIBUTION | 1 | in part | MV3 | M176 |
| 304 | stratagem | Wrath of the Doomed | RAGE-FUELLED RESPONSE | 1 | in part | none | M176 |

## Dark Angels

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 305 | datasheet ability |  | Book of Salvation | 1 | whole | none | M179 |
| 306 | datasheet ability |  | Braziers of Judgement | 1 | in part | none | M179 |
| 307 | datasheet ability |  | Cut Off Their Escape | 1 | in part | none | M179 |
| 308 | datasheet ability |  | Dark Angels Bodyguard | 1 | in part | none | M179 |
| 309 | datasheet ability |  | Deathwing | 1 | not at all | none | M179 |
| 310 | datasheet ability |  | Emnity for the Unworthy | 1 | in part | none | M179 |
| 311 | datasheet ability |  | Feared Interrogator | 1 | in part | none | M179 |
| 312 | datasheet ability |  | Grand Master of the Deathwing | 1 | in part | none | M179 |
| 313 | datasheet ability |  | Grand Master of the Ravenwing | 1 | in part | MV3 CD1 | M179 |
| 314 | datasheet ability |  | Icon of Old Caliban | 1 | whole | none | M179 |
| 315 | datasheet ability |  | Inner Circle | 1 | in part | ST1 | M179 |
| 316 | datasheet ability |  | Intractable Will | 1 | in part | none | M179 |
| 317 | datasheet ability |  | Knights of Caliban | 1 | in part | none | M179 |
| 318 | datasheet ability |  | Lightning-fast Manoeuvres | 1 | in part | none | M179 |
| 319 | datasheet ability |  | Master Strategist | 1 | in part | CD1 CD3 | M179 |
| 320 | datasheet ability |  | Masterful Tactician | 1 | in part | CD1 | M179 |
| 321 | datasheet ability |  | Primarch of the First Legion | 1 | in part | LT4 X4 | M181 |
| 322 | datasheet ability |  | Stasis Bomb | 1 | in part | DU1 | M179 |
| 323 | datasheet ability |  | Storm of Vengeance | 1 | in part | none | M179 |
| 324 | datasheet ability |  | Strikes of Retribution | 1 | in part | none | M179 |
| 325 | datasheet ability |  | Supreme Grand Master | 1 | whole | none | M179 |
| 326 | datasheet ability |  | Teleport Homer | 1 | in part | TK1 | M179 |
| 327 | datasheet ability |  | The Lion Helm | 1 | not at all | none | M179 |
| 328 | datasheet ability |  | The Spiritshield Helm | 1 | in part | none | M179 |
| 329 | datasheet ability |  | Watcher in the Dark | 1 | in part | none | M179 |
| 330 | detachment rule | Darkflight Pursuit | Black-winged Vigilance | 1 | not at all | AS1 | M176 |
| 331 | detachment rule | Inner Circle Task Force | Vowed Target | 1 | in part | AS1 | M176 |
| 332 | detachment rule | Wrath of the Rock | Dutiful Tenacity | 1 | in part | AS1 X4 | M176 |
| 333 | enhancement | Darkflight Pursuit | Nightforged Battery (Upgrade) | 1 | not at all | RR1 | M176 |
| 334 | enhancement | Darkflight Pursuit | Thundercowl Turbines (Upgrade) | 1 | not at all | none | M176 |
| 335 | enhancement | Inner Circle Task Force | Champion of the Deathwing | 1 | in part | none | M176 |
| 336 | enhancement | Inner Circle Task Force | Singular Will | 1 | not at all | none | M176 |
| 337 | enhancement | Wrath of the Rock | Ancient Weapons | 1 | in part | none | M176 |
| 338 | enhancement | Wrath of the Rock | Deathwing Assault | 1 | not at all | none | M176 |
| 339 | enhancement | Wrath of the Rock | Lord of the Ravenwing | 1 | in part | none | M176 |
| 340 | enhancement | Wrath of the Rock | Tempered in Battle (Aura) | 1 | whole | none | M176 |
| 341 | stratagem | Darkflight Pursuit | SKYBORNE SURVEILLANCE | 1 | in part | none | M176 |
| 342 | stratagem | Darkflight Pursuit | WE ARE VENGEANCE | 1 | in part | none | M176 |
| 343 | stratagem | Darkflight Pursuit | WINGS OF SHADOW | 1 | whole | none | M176 |
| 344 | stratagem | Inner Circle Task Force | DUTY UNTO DEATH | 1 | in part | none | M176 |
| 345 | stratagem | Inner Circle Task Force | RELIC TELEPORTARIUM | 1 | in part | none | M176 |
| 346 | stratagem | Inner Circle Task Force | WRATH OF THE LION | 1 | in part | none | M176 |
| 347 | stratagem | Wrath of the Rock | IN SACRIFICE, VICTORY | 1 | in part | OB1 | M176 |
| 348 | stratagem | Wrath of the Rock | INESCAPABLE JUSTICE | 1 | whole | none | M176 |
| 349 | stratagem | Wrath of the Rock | KNIGHTS OF IRON | 1 | in part | MV3 | M176 |
| 350 | stratagem | Wrath of the Rock | RELICS OF THE DARK AGE | 1 | whole | none | M176 |
| 351 | stratagem | Wrath of the Rock | TACTICAL MASTERY | 1 | whole | CD1 | M176 |
| 352 | wargear ability |  | Astartes Banner | 1 | not at all | none | M179 |
| 353 | wargear ability |  | Honour or Death | 1 | in part | none | M179 |
| 354 | wargear ability |  | Narthecium | 1 | in part | none | M179 |

## Deathwatch

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 355 | detachment rule | Black Spear Task Force | Mission Tactics | 1 | in part | CD4 AS1 | M177 |
| 356 | enhancement | Black Spear Task Force | Osseus Key | 1 | whole | none | M177 |
| 357 | enhancement | Black Spear Task Force | The Tome of Ectoclades | 1 | in part | CD3 | M177 |
| 358 | stratagem | Black Spear Task Force | KRAKEN ROUNDS | 1 | in part | WA3 | M177 |
| 359 | stratagem | Black Spear Task Force | SITE-TO-SITE TELEPORTATION | 1 | in part | none | M177 |

## Imperial Fists

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 360 | datasheet ability |  | Icon of Obstinacy | 1 | in part | none | M179 |
| 361 | datasheet ability |  | Rampart | 1 | in part | none | M179 |
| 362 | datasheet ability |  | Siege Captain | 1 | in part | none | M179 |
| 363 | datasheet ability |  | Signum Array | 1 | whole | none | M179 |
| 364 | detachment rule | Ceramite Sentinels | Adaptive Defence | 1 | in part | TR1 TR2 AS1 | M177 |
| 365 | enhancement | Ceramite Sentinels | Castellum Omnivox | 1 | not at all | AC1 | M177 |
| 366 | enhancement | Ceramite Sentinels | Defensive Mastery | 1 | whole | none | M177 |
| 367 | enhancement | Ceramite Sentinels | Honour Indefatigable | 1 | in part | none | M177 |
| 368 | enhancement | Ceramite Sentinels | Spy-skull Datalink | 1 | whole | none | M177 |
| 369 | stratagem | Ceramite Sentinels | AUGMENTED TARGETING | 1 | in part | TR2 | M177 |
| 370 | stratagem | Ceramite Sentinels | ESTABLISH SUPREMACY | 1 | in part | MV4 TR2 | M177 |
| 371 | stratagem | Ceramite Sentinels | EVASIVE REPOSITIONING | 1 | in part | TR2 | M177 |
| 372 | stratagem | Ceramite Sentinels | PRIORITY STRIKE | 1 | in part | none | M177 |
| 373 | stratagem | Ceramite Sentinels | STAND TO THE END | 1 | in part | TR2 | M177 |

## Iron Hands

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 374 | datasheet ability |  | Cerebrex Logic Engine | 1 | in part | AS4 | M179 |
| 375 | datasheet ability |  | Cold and Calculating | 1 | in part | CD4 | M179 |
| 376 | datasheet ability |  | Master of the Forge | 1 | in part | none | M179 |
| 377 | datasheet ability |  | Rites of Tempering | 1 | in part | none | M179 |
| 378 | detachment rule | Medusa's Wrath | New Rule | 1 | in part | none | M177 |
| 379 | enhancement | Medusa's Wrath | Adept of the Omnissiah | 1 | in part | none | M177 |
| 380 | enhancement | Medusa's Wrath | Master of the Machine War | 1 | in part | CD1 | M177 |
| 381 | enhancement | Medusa's Wrath | Target Augury Web | 1 | in part | none | M177 |
| 382 | enhancement | Medusa's Wrath | The Flesh is Weak | 1 | in part | none | M177 |
| 383 | stratagem | Medusa's Wrath | ANCIENT FURY | 1 | in part | none | M177 |
| 384 | stratagem | Medusa's Wrath | METHODICAL BRUTALITY | 1 | in part | none | M177 |
| 385 | stratagem | Medusa's Wrath | POWER OF THE MACHINE SPIRIT | 1 | in part | ST2 | M177 |
| 386 | stratagem | Medusa's Wrath | SPIRITS OF IRON | 1 | in part | none | M177 |
| 387 | stratagem | Medusa's Wrath | UNBOWED CONVICTION | 1 | in part | none | M177 |
| 388 | stratagem | Medusa's Wrath | VENGEFUL ANIMUS | 1 | in part | none | M177 |

## Raven Guard

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 389 | datasheet ability |  | Blackwing Mantle | 1 | in part | none | M179 |
| 390 | datasheet ability |  | Echo of the Ravenspire | 1 | in part | none | M179 |
| 391 | datasheet ability |  | Master of Shadows | 1 | in part | none | M179 |
| 392 | datasheet ability |  | Trifold Path of Shadow | 1 | not at all | none | M179 |
| 393 | detachment rule | Shadowmark Talon | Masters of Shadow | 1 | in part | none | M177 |
| 394 | enhancement | Shadowmark Talon | Blackwing Shroud | 1 | whole | none | M177 |
| 395 | enhancement | Shadowmark Talon | Coronal Susurrant | 1 | not at all | ST1 | M177 |
| 396 | enhancement | Shadowmark Talon | Hunter's Instincts | 1 | not at all | none | M177 |
| 397 | enhancement | Shadowmark Talon | Umbral Raptor | 1 | not at all | none | M177 |
| 398 | stratagem | Shadowmark Talon | FEINT AND THRUST | 1 | in part | CD3 | M177 |
| 399 | stratagem | Shadowmark Talon | INTO DARKNESS | 1 | in part | none | M177 |
| 400 | stratagem | Shadowmark Talon | LAY LOW THE TYRANTS | 1 | in part | none | M177 |
| 401 | stratagem | Shadowmark Talon | MURDEROUS FUSILLADE | 1 | in part | none | M177 |
| 402 | stratagem | Shadowmark Talon | RAPTORIAL VIGILANCE | 1 | in part | none | M177 |
| 403 | stratagem | Shadowmark Talon | SUPPRESSED WEAPONS | 1 | in part | HD1 | M177 |

## Salamanders

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 404 | datasheet ability |  | Forgefather | 1 | in part | WA2 | M179 |
| 405 | datasheet ability |  | Lord of the Pyroclasts | 1 | not at all | none | M179 |
| 406 | datasheet ability |  | Seeker of the Unfound | 1 | not at all | none | M179 |
| 407 | datasheet ability |  | Unto the Anvil | 1 | in part | CD4 | M179 |
| 408 | detachment rule | Forgefather's Seekers | Vulkan's Quest | 1 | in part | CD2 AS3 AC1 AS1 | M177 |
| 409 | enhancement | Forgefather's Seekers | Adamantine Mantle | 1 | whole | none | M177 |
| 410 | enhancement | Forgefather's Seekers | Forged in Battle | 1 | not at all | none | M177 |
| 411 | enhancement | Forgefather's Seekers | Immolator | 1 | in part | none | M177 |
| 412 | enhancement | Forgefather's Seekers | War-tempered Artifice | 1 | in part | none | M177 |
| 413 | stratagem | Forgefather's Seekers | BLAZING EARTH | 1 | in part | CN3 | M177 |
| 414 | stratagem | Forgefather's Seekers | BURNING VENGEANCE | 1 | in part | TP1 | M177 |
| 415 | stratagem | Forgefather's Seekers | CRUCIBLE OF BATTLE | 1 | in part | none | M177 |
| 416 | stratagem | Forgefather's Seekers | FORGED IN FIRE | 1 | in part | WA1 | M177 |
| 417 | stratagem | Forgefather's Seekers | IMMOLATION PROTOCOLS | 1 | in part | WA2 | M177 |
| 418 | stratagem | Forgefather's Seekers | WRATH AND RUIN | 1 | in part | CD1 | M177 |

## Space Wolves

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 419 | army rule |  | Curse of the Wulfen | 1 | in part | TP2 | M179 |
| 420 | army rule |  | Headhunters | 1 | not measured | X7 | M179 |
| 421 | army rule |  | Hunting Hounds | 1 | not at all | none | M179 |
| 422 | army rule |  | Let Loose the Wolves | 1 | not measured | LT6 X7 | M181 |
| 423 | datasheet ability |  | Ancient Tactician | 1 | in part | none | M179 |
| 424 | datasheet ability |  | Anvil of Endurance | 1 | in part | none | M179 |
| 425 | datasheet ability |  | Battle-lust | 1 | whole | none | M179 |
| 426 | datasheet ability |  | Berserk Charge | 1 | not at all | none | M179 |
| 427 | datasheet ability |  | Bestial Fury | 1 | whole | none | M179 |
| 428 | datasheet ability |  | Bestial Rage | 1 | in part | none | M179 |
| 429 | datasheet ability |  | Champion of the Kingsguard | 1 | in part | none | M179 |
| 430 | datasheet ability |  | Cunning Hunters | 1 | in part | none | M179 |
| 431 | datasheet ability |  | Deadly Stalkers | 1 | in part | none | M179 |
| 432 | datasheet ability |  | Fervour of the Ancients | 1 | in part | none | M179 |
| 433 | datasheet ability |  | Force of Untamed Destruction | 1 | not at all | X3 | M179 |
| 434 | datasheet ability |  | Gift of the Iron Wolf | 1 | in part | none | M179 |
| 435 | datasheet ability |  | Guile of the Wolf | 1 | whole | CD3 | M179 |
| 436 | datasheet ability |  | Hammer Blow | 1 | in part | none | M179 |
| 437 | datasheet ability |  | Heroic Last Stand | 1 | in part | none | M179 |
| 438 | datasheet ability |  | High King of Fenris | 1 | in part | none | M179 |
| 439 | datasheet ability |  | Iron Priest | 1 | in part | none | M179 |
| 440 | datasheet ability |  | Judgement of the Omnissiah | 1 | in part | none | M179 |
| 441 | datasheet ability |  | Murder-maker | 1 | in part | none | M179 |
| 442 | datasheet ability |  | Oathbound | 1 | in part | none | M179 |
| 443 | datasheet ability |  | Old Greymanes | 1 | not at all | LT6 | M181 |
| 444 | datasheet ability |  | Predatory Instinct | 1 | in part | none | M179 |
| 445 | datasheet ability |  | Rugged Resilience | 1 | in part | none | M179 |
| 446 | datasheet ability |  | Savage Frenzy | 1 | in part | none | M179 |
| 447 | datasheet ability |  | Slayer’s Oath | 1 | in part | none | M179 |
| 448 | datasheet ability |  | Tempered Ferocity | 1 | in part | none | M179 |
| 449 | datasheet ability |  | Thunderous Charge | 1 | whole | none | M179 |
| 450 | datasheet ability |  | Violent Fury | 1 | not at all | none | M179 |
| 451 | datasheet ability |  | War Howl | 1 | in part | none | M179 |
| 452 | datasheet ability |  | Wind Walker | 1 | in part | none | M179 |
| 453 | detachment rule | Champions of Fenris | The Great Wolf Watches | 1 | in part | none | M176 |
| 454 | detachment rule | Saga of the Beastslayer | Legendary Slayers | 1 | not at all | none | M176 |
| 455 | detachment rule | Saga of the Great Wolf | Master of Wolves | 1 | in part | CD4 AS1 LT5 | M181 |
| 456 | enhancement | Champions of Fenris | A Giant Amongst Giants | 1 | in part | none | M176 |
| 457 | enhancement | Champions of Fenris | Preyslayer | 1 | in part | none | M176 |
| 458 | enhancement | Saga of the Beastslayer | Hunter's Guile | 1 | whole | none | M176 |
| 459 | enhancement | Saga of the Beastslayer | Wolf-Touched | 1 | not at all | none | M176 |
| 460 | enhancement | Saga of the Great Wolf | Chariots of the Storm | 1 | whole | none | M176 |
| 461 | enhancement | Saga of the Great Wolf | Grimnar's Mark | 1 | in part | none | M176 |
| 462 | enhancement | Saga of the Great Wolf | Howlmaw | 1 | in part | none | M176 |
| 463 | enhancement | Saga of the Great Wolf | Skjald's Foretelling | 1 | whole | none | M176 |
| 464 | stratagem | Champions of Fenris | BIRTH OF A SAGA | 1 | in part | none | M176 |
| 465 | stratagem | Champions of Fenris | CHAMPION'S GUIDANCE | 1 | in part | none | M176 |
| 466 | stratagem | Champions of Fenris | HEROIC RESOLVE | 1 | in part | none | M176 |
| 467 | stratagem | Saga of the Beastslayer | CO-ORDINATED STRIKE | 1 | in part | none | M176 |
| 468 | stratagem | Saga of the Beastslayer | IMPETUOSITY | 1 | in part | none | M176 |
| 469 | stratagem | Saga of the Beastslayer | UNBRIDLED FEROICITY | 1 | whole | none | M176 |
| 470 | stratagem | Saga of the Great Wolf | BATTLE INSTINCTS | 1 | in part | none | M176 |
| 471 | stratagem | Saga of the Great Wolf | EYE OF THE PACK | 1 | in part | RR1 | M176 |
| 472 | stratagem | Saga of the Great Wolf | FANGS OF THE PACK | 1 | whole | none | M176 |
| 473 | stratagem | Saga of the Great Wolf | FENRISIAN FEROCITY | 1 | in part | MV3 | M176 |
| 474 | stratagem | Saga of the Great Wolf | GRIMNAR'S COMMAND | 1 | whole | CD1 | M176 |
| 475 | stratagem | Saga of the Great Wolf | WOLF TOTEMS | 1 | in part | none | M176 |
| 476 | wargear ability |  | Death Totem | 2 | in part | none | M179 |
| 477 | wargear ability |  | Storm Shield | 1 | not measured | X7 | M179 |

## Ultramarines

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 478 | army rule |  | Codex Adept | 1 | whole | CD3 | M179 |
| 479 | core ability |  | Leader of Astartes | 1 | not measured | X8 | M179 |
| 480 | datasheet ability |  | Author of the Codex | 1 | in part | CD1 CD3 | M179 |
| 481 | datasheet ability |  | Calgar's Champion | 1 | not measured | X7 | M179 |
| 482 | datasheet ability |  | Captain of the Honour Guard | 1 | not at all | LT7 | M181 |
| 483 | datasheet ability |  | Glory of Ultramar | 1 | in part | none | M179 |
| 484 | datasheet ability |  | Honour Guard of Macragge | 1 | in part | none | M179 |
| 485 | datasheet ability |  | Honour of Ultramar | 1 | in part | none | M179 |
| 486 | datasheet ability |  | Honour or Death | 1 | in part | none | M179 |
| 487 | datasheet ability |  | Knight Champion of Macragge | 1 | in part | none | M179 |
| 488 | datasheet ability |  | Master Tactician | 1 | in part | CD1 | M179 |
| 489 | datasheet ability |  | Press the Attack | 1 | in part | CD4 | M179 |
| 490 | datasheet ability |  | Primarch of the XIII (Aura) | 1 | in part | none | M179 |
| 491 | datasheet ability |  | Righteous Fury | 1 | in part | CN2 | M179 |
| 492 | datasheet ability |  | Strategium Command | 1 | whole | none | M179 |
| 493 | datasheet ability |  | Supreme Commander | 1 | not at all | X3 | M179 |
| 494 | datasheet ability |  | Thunderhawk Insertion | 1 | in part | AS4 | M179 |
| 495 | datasheet ability |  | Veteran Bodyguard | 1 | not measured | X7 | M179 |
| 496 | detachment rule | Blade of Ultramar | Mastered Doctrines | 1 | in part | CD2 AS3 | M177 |
| 497 | enhancement | Blade of Ultramar | Armour of Antoninus | 1 | in part | none | M177 |
| 498 | enhancement | Blade of Ultramar | Oath of Macragge | 1 | in part | CD4 | M177 |
| 499 | enhancement | Blade of Ultramar | Student of the Codex | 1 | not at all | CD3 | M177 |
| 500 | enhancement | Blade of Ultramar | Veteran of Behemoth | 1 | whole | none | M177 |
| 501 | stratagem | Blade of Ultramar | PRACTICAL TACTICS | 1 | in part | none | M177 |
| 502 | stratagem | Blade of Ultramar | TACTICAL FORESIGHT | 1 | in part | none | M177 |

## White Scars

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 503 | datasheet ability |  | For the Khan! | 1 | whole | none | M179 |
| 504 | datasheet ability |  | Skilled Riders | 1 | not at all | MV3 | M179 |
| 505 | datasheet ability |  | Spear of Chogoris | 1 | in part | CD4 | M179 |
| 506 | datasheet ability |  | Trophy Taker | 1 | in part | none | M179 |
| 507 | detachment rule | Spearpoint Task Force | Storm-Swift Onslaught | 1 | in part | CD2 AS1 | M177 |
| 508 | enhancement | Spearpoint Task Force | Chogorian Huntmaster (Upgrade) | 1 | not at all | none | M177 |
| 509 | enhancement | Spearpoint Task Force | Hunter's Eye | 1 | not at all | none | M177 |
| 510 | enhancement | Spearpoint Task Force | Spearpoint Paragon | 1 | in part | none | M177 |
| 511 | enhancement | Spearpoint Task Force | Stormseer's Wisdom | 1 | in part | none | M177 |
| 512 | stratagem | Spearpoint Task Force | EVASIVE MANOEUVERS | 1 | in part | none | M177 |
| 513 | stratagem | Spearpoint Task Force | FLAWLESS RIDERS | 1 | in part | MV3 | M177 |
| 514 | stratagem | Spearpoint Task Force | HUNTER'S INSTINCTS | 1 | in part | none | M177 |
| 515 | stratagem | Spearpoint Task Force | MOBILE LETHALITY | 1 | in part | none | M177 |
| 516 | stratagem | Spearpoint Task Force | SPEAR THRUST AND SABRE SWING | 1 | in part | none | M177 |
| 517 | stratagem | Spearpoint Task Force | WITHDRAW AND REGROUP | 1 | in part | none | M177 |

## Several chapters

| # | Where | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---|---:|---|---|---|
| 518 | Blood Angels, Dark Angels, Space Wolves, Ultramarines | datasheet ability |  | Chief Librarian (Psyker level 3) | 4 | not at all | PS1 X4 | M179 |
| 519 | Black Templars, Dark Angels | datasheet ability |  | Litanies of the Devout | 2 | in part | none | M179 |
| 520 | Dark Angels, Ultramarines | datasheet ability |  | Psychic Hood (Ezekiel) | 3 | in part | none | M179 |
| 521 | Black Templars, Blood Angels | datasheet ability |  | Sigismund's Heir | 2 | in part | none | M179 |
| 522 | Dark Angels, Imperial Fists | stratagem | Wrath of the Rock | LION'S WILL | 2 | in part | none | M176 |

## The allied units the catalogues offer

| # | Where | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---|---:|---|---|---|
| 523 | Agents of the Imperium | army rule |  | Assigned Agents | 1 | in part | LT8 | M181 |
| 524 | Agents of the Imperium | army rule |  | Authority of the Inquisition | 1 | in part | TP2 | M180 |
| 525 | Agents of the Imperium | army rule |  | Power of the Rosette | 1 | in part | none | M180 |
| 526 | Agents of the Imperium | army rule |  | Shadow Assignment | 1 | in part | X3 | M180 |
| 527 | Agents of the Imperium | datasheet ability |  | Abomination | 1 | in part | none | M180 |
| 528 | Agents of the Imperium | datasheet ability |  | Acrobatic Escape | 1 | in part | LT9 | M181 |
| 529 | Agents of the Imperium | datasheet ability |  | Attached Unit | 1 | in part | AT1 AS4 | M180 |
| 530 | Agents of the Imperium | datasheet ability |  | Backroom Deals | 1 | in part | AS4 | M180 |
| 531 | Agents of the Imperium | datasheet ability |  | Breaching Team | 1 | whole | none | M180 |
| 532 | Agents of the Imperium | datasheet ability |  | CAT Unit | 1 | whole | none | M180 |
| 533 | Agents of the Imperium | datasheet ability |  | Cherub | 1 | in part | none | M180 |
| 534 | Agents of the Imperium | datasheet ability |  | Dead-shot | 1 | in part | LT10 | M181 |
| 535 | Agents of the Imperium | datasheet ability |  | Death to the Alien | 1 | in part | none | M180 |
| 536 | Agents of the Imperium | datasheet ability |  | Death to the Alien | 1 | in part | none | M180 |
| 537 | Agents of the Imperium | datasheet ability |  | Dedication to Duty | 1 | whole | none | M180 |
| 538 | Agents of the Imperium | datasheet ability |  | Defenders of the Faith | 1 | in part | none | M180 |
| 539 | Agents of the Imperium | datasheet ability |  | Etheric Emergence | 1 | in part | none | M180 |
| 540 | Agents of the Imperium | datasheet ability |  | Frenzon | 1 | whole | none | M180 |
| 541 | Agents of the Imperium | datasheet ability |  | Gaze into the Empyrean (Psychic) | 1 | not at all | none | M180 |
| 542 | Agents of the Imperium | datasheet ability |  | Gheistskull | 1 | in part | ST2 | M180 |
| 543 | Agents of the Imperium | datasheet ability |  | Hammerhand (Psychic) | 1 | in part | none | M180 |
| 544 | Agents of the Imperium | datasheet ability |  | High-handed Authority | 2 | in part | X2 | M171 |
| 545 | Agents of the Imperium | datasheet ability |  | Holy Hatred | 1 | whole | none | M180 |
| 546 | Agents of the Imperium | datasheet ability |  | Imperial Law | 1 | whole | none | M180 |
| 547 | Agents of the Imperium | datasheet ability |  | Incensor Cherub | 1 | in part | none | M180 |
| 548 | Agents of the Imperium | datasheet ability |  | Inquisitorial Henchmen | 1 | in part | X3 | M180 |
| 549 | Agents of the Imperium | datasheet ability |  | Loyal Henchmen | 1 | in part | none | M180 |
| 550 | Agents of the Imperium | datasheet ability |  | Malefic Wardings (Psychic) | 1 | in part | SV1 | M180 |
| 551 | Agents of the Imperium | datasheet ability |  | Masters of Close Confines | 1 | in part | none | M180 |
| 552 | Agents of the Imperium | datasheet ability |  | Merciless Judgement | 1 | whole | none | M180 |
| 553 | Agents of the Imperium | datasheet ability |  | Ministorum Sermon | 1 | in part | none | M180 |
| 554 | Agents of the Imperium | datasheet ability |  | Navy Bodyguards | 1 | in part | X3 | M180 |
| 555 | Agents of the Imperium | datasheet ability |  | No Mercy | 1 | whole | none | M180 |
| 556 | Agents of the Imperium | datasheet ability |  | On My Signal, Fire! | 1 | in part | none | M180 |
| 557 | Agents of the Imperium | datasheet ability |  | Overkill | 1 | in part | none | M180 |
| 558 | Agents of the Imperium | datasheet ability |  | Psychic Veil (Psychic) | 1 | in part | none | M180 |
| 559 | Agents of the Imperium | datasheet ability |  | Psyoculum | 1 | whole | none | M180 |
| 560 | Agents of the Imperium | datasheet ability |  | Reign of Confusion | 1 | in part | none | M180 |
| 561 | Agents of the Imperium | datasheet ability |  | Rites of Teleportation | 1 | not at all | AS4 | M180 |
| 562 | Agents of the Imperium | datasheet ability |  | Self-repair | 1 | in part | none | M180 |
| 563 | Agents of the Imperium | datasheet ability |  | Shieldbreaker | 1 | in part | WA5 | M180 |
| 564 | Agents of the Imperium | datasheet ability |  | Soulless Horror | 1 | in part | none | M180 |
| 565 | Agents of the Imperium | datasheet ability |  | Spy Network | 1 | in part | LT11 | M181 |
| 566 | Agents of the Imperium | datasheet ability |  | Third Eye (Psychic) | 1 | whole | none | M180 |
| 567 | Agents of the Imperium | datasheet ability |  | Tox‑cycler | 1 | in part | none | M180 |
| 568 | Agents of the Imperium | datasheet ability |  | Warrant of Trade | 1 | in part | CN3 | M180 |
| 569 | Agents of the Imperium | datasheet ability |  | Xenos Hunter | 1 | in part | none | M180 |
| 570 | Agents of the Imperium | datasheet ability |  | Your Vigil is Not Yet Ended | 1 | in part | X2 | M171 |
| 571 | Agents of the Imperium | datasheet ability |  | Zealot (1 key Crucible content, out: M171) | 2 | whole | none | M180 |
| 572 | Agents of the Imperium | wargear ability |  | Psychic gifts | 1 | whole | none | M180 |
| 573 | Agents of the Imperium | wargear ability |  | Simulacrum Imperialis | 1 | whole | none | M180 |
| 574 | Imperial Knights | army rule |  | Code Chivalric | 2 | in part | X1 | M180 |
| 575 | Imperial Knights | army rule |  | Devastating Wounds | 1 | not at all | X3 | M180 |
| 576 | Imperial Knights | army rule |  | Invulnerable Save (4+*) | 1 | whole | none | M180 |
| 577 | Imperial Knights | army rule |  | Invulnerable Save (5+*) | 2 | whole | none | M180 |
| 578 | Imperial Knights | army rule |  | Ion Aegis (Aura) | 1 | whole | none | M180 |
| 579 | Imperial Knights | datasheet ability |  | Aggressive Assault | 1 | in part | none | M180 |
| 580 | Imperial Knights | datasheet ability |  | Damaged: 1-10 Wounds Remaining | 6 | whole | none | M180 |
| 581 | Imperial Knights | datasheet ability |  | Damaged: 1-5 Wounds Remaining | 3 | whole | none | M180 |
| 582 | Imperial Knights | datasheet ability |  | Damaged: 1-6 Wounds Remaining | 1 | whole | none | M180 |
| 583 | Imperial Knights | datasheet ability |  | Exemplar of the Code | 1 | in part | none | M180 |
| 584 | Imperial Knights | datasheet ability |  | Grav-pinned | 1 | in part | none | M180 |
| 585 | Imperial Knights | datasheet ability |  | Impetuous Glory | 1 | in part | none | M180 |
| 586 | Imperial Knights | datasheet ability |  | Macro-extinction Protocols | 1 | in part | none | M180 |
| 587 | Imperial Knights | datasheet ability |  | Martial Pride | 1 | not at all | none | M180 |
| 588 | Imperial Knights | datasheet ability |  | Protection Protocols | 1 | in part | none | M180 |
| 589 | Imperial Knights | datasheet ability |  | Punishing Salvoes | 1 | in part | CN2 | M180 |
| 590 | Imperial Knights | datasheet ability |  | Ram Jets | 1 | in part | CN3 | M180 |
| 591 | Imperial Knights | datasheet ability |  | Repair Auto-simulacra | 1 | in part | none | M180 |
| 592 | Imperial Knights | datasheet ability |  | Saturation Fire | 1 | whole | none | M180 |
| 593 | Imperial Knights | datasheet ability |  | Searing Flames | 1 | in part | none | M180 |
| 594 | Imperial Knights | datasheet ability |  | Seasoned Noble | 1 | in part | none | M180 |
| 595 | Imperial Knights | datasheet ability |  | Selfless Protector | 1 | in part | LT12 | M181 |
| 596 | Imperial Knights | datasheet ability |  | Shock Charge | 1 | in part | none | M180 |
| 597 | Imperial Knights | datasheet ability |  | Storm of Bolts | 1 | in part | none | M180 |
| 598 | Imperial Knights | datasheet ability |  | Suppression Protocols | 1 | in part | none | M180 |
| 599 | Imperial Knights | datasheet ability |  | Thin Their Ranks | 1 | whole | none | M180 |
| 600 | Imperial Knights | datasheet ability |  | Thundercharge | 1 | whole | none | M180 |
| 601 | Imperial Knights | datasheet ability |  | Thundershock | 1 | in part | none | M180 |
| 602 | Imperial Knights | datasheet ability |  | Titan Hunter | 1 | in part | none | M180 |
| 603 | Imperial Knights | wargear ability |  | Blast | 1 | not at all | X3 | M180 |
| 604 | Imperial Knights | wargear ability |  | Chainbreaker | 1 | in part | none | M180 |
| 605 | Imperial Knights | wargear ability |  | Damaged: 1-9 Wounds Remaining | 10 | whole | none | M180 |
| 606 | Imperial Knights | wargear ability |  | Deadly Demise | 1 | in part | X3 | M180 |
| 607 | Imperial Knights | wargear ability |  | Legendary Freeblade | 1 | in part | none | M180 |
| 608 | Imperial Knights | wargear ability |  | Super-Heavy Walker | 1 | in part | X3 | M180 |
| 609 | Imperial Knights | wargear ability |  | Sustained Hits | 1 | in part | X3 | M180 |
