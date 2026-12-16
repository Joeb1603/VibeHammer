# Batch 4.2 survey (M157, D-163)

Every rule text not applied in the Chaos Space Marines and Tyranids catalogues at M157 (399 the factions' own, 150 more from the allied units the Chaos Space Marines catalogue offers: 549 texts, 594 source keys), read by hand. **Cases** are the new block cases the rule needs (legend below; none: today's blocks express it, only its record is left). **Record** is the milestone that writes its record (none: not a record, D-163 section 5). **Keys** is how many source keys share the text. **Reader** is the sentence-form reader's verdict (D-157), for comparison. The same rows, with each text's hash, are `batch42_survey.json`; `D163_Survey` checks that every rule not applied in the two catalogues has a row. Written once by M157, not regenerated: each record milestone applies its rows. M164 (D-170) added rows 550-556: the hull datasheets' abilities, read once their footprints were sourced (the reader was not run on them: "not measured"). M166 (D-172) added rows 557-563 the same way: the Tyranid hull datasheets' abilities.

## Totals

| Record | Rules | Keys | Need no new case |
|---|---:|---:|---:|
| M162 | 68 | 68 | 14 |
| M163 | 85 | 85 | 16 |
| M164 | 88 | 92 | 20 |
| M165 | 82 | 82 | 19 |
| M166 | 70 | 88 | 22 |
| M167 | 134 | 157 | 52 |
| M168 | 26 | 26 | 0 |
| none | 10 | 10 | 0 |
| all | 563 | 608 | 143 |

## The cases

| Case | Built in | Kind | What | Rules |
|---|---|---|---|---:|
| C1 | M158 | condition | below Starting Strength, Below Half-strength, at Starting Strength (the unit, an attack's target or attacker) | 22 |
| C2 | M158 | condition | Battle-shocked or not (the unit, the target, the attacker, an aura's units); ending a unit's battle-shock | 18 |
| C3 | M158 | condition | this turn or phase: made a Charge move, Advanced, Fell Back, disembarked, arrived from Reserves, set up with Deep Strike or as Reinforcements, selected as a target of attacks, chose a rule; a count of other units that charged | 19 |
| C4 | M158 | condition | objective range of the unit itself (any, one you control, one you don't control), a selected objective, a charge target's | 12 |
| C5 | M158 | condition | zones and edges: wholly within N" of the opponent's deployment zone, within 6" of a battlefield edge | 3 |
| C6 | M158 | condition | the effect's own unit's keywords as a rider (the Marks: "if your unit is a KHORNE unit", SOUL FORGE, HARVESTER, BATTLELINE, MOUNTED); a unit's own ability | 13 |
| C7 | M158 | condition | near other units: within N" (or Engagement Range) of friendly or enemy units of a filter, within Synapse Range, no other enemy unit near the target | 15 |
| C8 | M158 | condition | the unit's make-up: contains a named model type, N or more models, every other model DAMNED, a model's wargear | 13 |
| C9 | M158 | condition | the attack: S greater than the target's T, a Psychic Attack, the closest eligible target, a Hidden target, hit by [PSYCHIC] attacks | 14 |
| C10 | M158 | condition | a roll step's own modifiers (+1 within range of an objective you control, +1 per Battle-shocked enemy unit, -1 if DAMNED) and a test's result (8 or more) | 5 |
| C11 | M158 | condition | the rest: battle size, battle round, the Warlord is X, visible to a named model, attached at the start of the battle, once per turn per target | 7 |
| W1 | M158 | who | an effect on a selected unit, friendly or enemy: its own attacks, characteristics and rolls (Hypnotic Gaze, Nurgle's Rot, Forge's Blessing) | 20 |
| W2 | M158 | who | an aura on enemy units: their characteristics, attacks and tests (Fearsome, Encephalic Diffusion, Mind-breaking Mutations) | 13 |
| W3 | M158 | who | some models of a unit or of an aura: CHARACTER, Bodyguard, DAMNED or WAR DOG models | 17 |
| W4 | M158 | who | a named state on a selected unit (disrupted, aflame, grav-pinned, suppressed, tethered, Afflicted) and a victim re-selected when destroyed (hated foe, quarry, prey) | 10 |
| D1 | M158 | duration | until the start of your next turn or of your next Movement or Shooting phase, until the end of your opponent's next turn or your next Fight phase, while this model is on the battlefield, until this unit has shot | 11 |
| F2 | M158 | select | one option, or N at random by dice (duplicates no effect, the dice re-rolled where a rule says); each option once per battle | 2 |
| T1 | M159 | trigger | has fought; after resolving the attacks of a unit selected to shoot or fight | 6 |
| T2 | M159 | trigger | this unit or model destroys an enemy unit or model (of a filter, the first time, by a weapon) | 19 |
| T3 | M159 | trigger | a model of this unit, or a friendly unit, is destroyed ("just destroyed" stratagem targets, before the last model is removed) | 4 |
| T4 | M159 | trigger | an enemy unit or model is destroyed (within N", with Deadly Demise, the selected victim) | 6 |
| T5 | M159 | trigger | a unit is set up on the battlefield (from Reserves, with Deep Strike, disembarking), friendly or enemy | 7 |
| T6 | M159 | trigger | a Charge move made or ended; a charge declared (its targets), by this unit or at it | 12 |
| T7 | M159 | trigger | just after a unit Advances or Falls Back; selected to Advance, Fall Back or make a Normal move (friendly or enemy) | 11 |
| T8 | M159 | trigger | 08.03's Battle-shock step: the opponent's units below Starting Strength take tests (no other test that phase) | 5 |
| T9 | M159 | trigger | the start of the Reinforcements step | 2 |
| T10 | M159 | trigger | a unit takes or fails a Battle-shock or Leadership test; re-rolling such tests | 4 |
| T11 | M159 | trigger | a Dark Pact (or a Desperate Pact, or invoking a contract) and its outcome: passed, the result, the ability gained; riders on it (both abilities, +1 mortal wound, -1 to its test, re-roll its test, passed automatically) | 19 |
| T12 | M159 | trigger | the others: a saving throw failed, a mortal wound suffered, the start of the battle, an own unit ends a move, an enemy unit has shot or targets this unit | 10 |
| T13 | M159 | do | fight on death variants: no roll, +1 or -1 by keyword, only when destroyed by a melee attack | 5 |
| K1 | M159 | step | a dice pool: N D6 (fixed, per model, per model engaged, per wound remaining, per attack allocated), each X+ a mortal wound (or D3), with a cap | 9 |
| K2 | M159 | step | each enemy unit within N" or Engagement Range of the rule's models: a test, a roll or mortal wounds | 16 |
| K3 | M159 | step | healing forms: a model regains up to N lost wounds (no revive), all lost wounds, a selected unit's model; returning models by keyword or Bodyguard | 19 |
| K4 | M159 | step | a test as a gate: a passed Leadership test gains CP, a failed Battle-shock test adds an effect | 3 |
| K5 | M159 | step | a model of the rule's own unit destroyed as its cost | 4 |
| K6 | M159 | step | a roll table whose rows are effects, not only mortal wounds | 6 |
| R1 | M160 | reserves | a unit removed from the battlefield into Strategic Reserves by a rule | 12 |
| R2 | M160 | reserves | set-up permissions: from battle round 1 or as a round later, more than N" from enemy units, not counted to the limits, the Declare Battle Formations step's choices | 9 |
| R3 | M160 | reserves | set-up denial: enemy units from Reserves not within N", an arrival stopped on a roll | 4 |
| M1 | M160 | move | the Advance: no roll and +N" instead, its roll modified, modifiers to M, Advance and Charge rolls ignored | 11 |
| M2 | M160 | move | moving through models and terrain (Desperate Escape passed, the tall-terrain D6) | 4 |
| M3 | M160 | move | surge moves from a rule (D6, D6+2), their re-roll and an objective as destination | 7 |
| M4 | M160 | move | a rule's move: D3+3", by keyword, a Fall Back move, ending as close as possible to a unit | 5 |
| M5 | M160 | move | pile-in and consolidation distances (6" instead of 3", +3") | 3 |
| M6 | M160 | move | Desperate Escape tests forced and modified, an enemy unit made to Remain Stationary, an Advance forbidden near a unit | 5 |
| G1 | M161 | grant | core abilities: Lone Operative, Infiltrators, Scouts X", Deep Strike | 14 |
| G2 | M161 | grant | weapon abilities: [PRECISION], [HAZARDOUS], [ANTI-X Y+], [INDIRECT FIRE], [PISTOL], [SUSTAINED HITS D3], by a target's condition | 14 |
| G3 | M161 | grant | saves by attack type: an invulnerable save against ranged attacks, Feel No Pain against mortal wounds or Psychic Attacks, Sv against ranged attacks | 5 |
| G4 | M161 | grant | cover and eligibility: cannot have the Benefit of Cover, not eligible to charge or shoot, targeted only from within N" | 14 |
| G5 | M161 | modify | values: halve D or OC, W, detection range, AP on a Critical Wound, every successful wound critical, a weapon by name, another rule's range, Deadly Demise without its roll, a rolled amount | 22 |
| G6 | M161 | rule | rules about rules: an ability lost or granted, another rule's options, limit or aura membership (Synapse Range, Feed the Swarm) | 16 |
| S1 | M161 | stratagem | cost changes: the opponent's stratagem +1CP, this model's stratagems at two, three or four times the cost | 6 |
| S2 | M161 | stratagem | core stratagems changed for a unit (0CP, -1CP, regardless of other uses), Fire Overwatch's hits and its use forbidden, restrictions between stratagems | 14 |
| S3 | M161 | stratagem | TARGET forms: up to N of a keyword or one other, two targets, a unit in Reserves, more than 3" from enemies | 3 |
| O1 | M161 | objective | an objective stays under your control until the opponent's level of control is greater (14.03 secured, by a rule) | 6 |
| U1 | M162 | muster | the Marks of Chaos as list building, their keywords | 2 |
| U2 | faction | muster | attachment, Warlord and keyword rules of the Muster Armies step | 7 |
| L1 | M168 | long tail | new units added to the army (Spore Mines, Ripper Swarms, Unending Waves, Seed Mucolids; M166, D-172) | 5 |
| L2 | M168 | long tail | a charge or shooting out of phase (Merciless Pursuit, Guns Blazing) | 2 |
| L3 | M168 | long tail | enemy units moved over during a move (Flying Horror, Slashing Dive) | 2 |
| L4 | M168 | long tail | treated as fewer models for [BLAST] (Preservation Imperative) | 1 |
| L5 | M168 | long tail | Tunnel Markers (Surprise Assault, Replenishing Swarms, Tunnel Network) | 3 |
| L6 | M168 | long tail | a Wound roll replaced by mortal wounds on another unit (Mortal Thralls) | 1 |
| L7 | M168 | long tail | datasheet abilities borrowed or swapped, models of another type added (Soul Link, Pink and Blue Horrors' Split) | 4 |
| L8 | M168 | long tail | a destroyed model set back up, or swapped in for another (Chirurgeon, Delightful Agonies, Falsehood) | 3 |
| L9 | M168 | long tail | a test before an enemy unit may target (Formless Horror) | 1 |
| L10 | M168 | long tail | a running tally across the battle (Tally of Pestilence) | 1 |
| L11 | M168 | long tail | a ranged weapon targeting a unit within Engagement Range, without the penalty to Hit rolls (Siege Shield; M164, D-170) | 1 |
| L12 | M168 | long tail | the Benefit of Cover from a model the rule's own model hides (Malign Cover; M164, D-170) | 1 |
| L13 | M168 | long tail | FORTIFICATION units: an enemy unit engaged only with them (Fortification; M164, D-170) | 1 |
| X1 | none | not in play | every effect needs another army faction (LEGIONES DAEMONICA, CHAOS KNIGHTS): not in play in a Chaos Space Marines army (22.02) | 9 |
| X2 | none | out | Crucible (answer 5) | 1 |
| X3 | faction | inventory | a definition the engine or an existing record already plays (Leader, Sustained Hits, Deep Strike, Shadow in the Warp, Hunter Organism) | 5 |
| X4 | faction | source | options BSData's text leaves out, from Wahapedia's rows (The Warmaster, Shadow Form); Afflicted defined only by Death Guard | 3 |

## Chaos Space Marines

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 151 | detachment rule | Chaos Cult | Desperate Devotion | 1 | in part | T7 C3 T11 | M163 |
| 152 | detachment rule | Creations of Bile | Creations of Bile | 1 | in part | F2 C11 W3 | M163 |
| 153 | detachment rule | Cult of the Arkifane | Soul Forge Boons | 1 | in part | none | M163 |
| 154 | detachment rule | Deceptors | Masters of Misdirection | 1 | in part | R2 G1 C11 | M163 |
| 155 | detachment rule | Devotees of Destruction | Rain of Ruin | 1 | not at all | none | M162 |
| 156 | detachment rule | Dread Talons | Terror Descends (Aura) | 1 | in part | T8 C1 W2 | M162 |
| 157 | detachment rule | Fellhammer Siege-host | Iron Fortitude | 1 | in part | C9 | M163 |
| 158 | detachment rule | Huron's Marauders | Tyrannical Motivation | 1 | in part | C11 | M163 |
| 159 | detachment rule | Murdertalon Raiders | Prey on the Weak | 1 | in part | C1 C2 | M162 |
| 160 | detachment rule | Nightmare Hunt | Terror Made Manifest | 1 | in part | T8 C1 C2 | M162 |
| 161 | detachment rule | Pactbound Zealots | Marks of Chaos | 1 | in part | U1 T11 C6 | M162 |
| 162 | detachment rule | Renegade Raiders | Raiders and Reavers | 1 | in part | none | M162 |
| 163 | detachment rule | Renegade Warband | Slaves to None | 1 | not at all | G6 U2 | M162 |
| 164 | detachment rule | Renegade Warband | Twisted Doctrine | 1 | in part | T7 T5 C2 | M162 |
| 165 | detachment rule | Renegade Warband | Vendetta | 1 | whole | none | M162 |
| 166 | detachment rule | Soulforged Warpack | Debt to the Soulforge | 1 | in part | T11 | M163 |
| 167 | detachment rule | Warpstrike Champions | Warp Portals | 1 | in part | R1 C11 | M163 |
| 168 | enhancement | Chaos Cult | Amulet of Tainted Vigour | 1 | in part | K3 | M163 |
| 169 | enhancement | Chaos Cult | Cultist's Brand | 1 | in part | C8 | M163 |
| 170 | enhancement | Chaos Cult | Incendiary Goad | 1 | in part | C1 W3 | M163 |
| 171 | enhancement | Chaos Cult | Warped Foresight | 1 | in part | G1 C6 | M163 |
| 172 | enhancement | Creations of Bile | Helm of All-Seeing | 1 | not at all | R3 | M163 |
| 173 | enhancement | Creations of Bile | Living Carapace | 1 | in part | G5 | M163 |
| 174 | enhancement | Creations of Bile | Prime Test Subject | 1 | whole | none | M163 |
| 175 | enhancement | Creations of Bile | Surgical Precision | 1 | in part | G2 | M163 |
| 176 | enhancement | Cult of the Arkifane | Crown of Worms | 1 | not at all | G5 | M163 |
| 177 | enhancement | Cult of the Arkifane | Cybinfernal Font | 1 | whole | none | M163 |
| 178 | enhancement | Cult of the Arkifane | Mark of the Soul Forges | 1 | whole | none | M163 |
| 179 | enhancement | Cult of the Arkifane | Wyredjinn | 1 | read block missing | C10 C4 | M163 |
| 180 | enhancement | Deceptors | Cursed Fang | 1 | in part | G2 | M163 |
| 181 | enhancement | Deceptors | Falsehood | 1 | in part | L8 R2 | M168 |
| 182 | enhancement | Deceptors | Shroud of Obfuscation | 1 | in part | G1 | M163 |
| 183 | enhancement | Deceptors | Soul Link | 1 | in part | L7 | M168 |
| 184 | enhancement | Devotees of Destruction | Eye Of Oblivion | 1 | in part | G5 W1 D1 | M162 |
| 185 | enhancement | Devotees of Destruction | Pact of Destruction | 1 | in part | T11 T2 K3 | M162 |
| 186 | enhancement | Dread Talons | Eater of Dread | 1 | in part | C10 | M162 |
| 187 | enhancement | Dread Talons | Night's Shroud | 1 | whole | none | M162 |
| 188 | enhancement | Dread Talons | Warp-fuelled Thrusters | 1 | in part | R1 | M162 |
| 189 | enhancement | Dread Talons | Willbreaker | 1 | in part | T1 | M162 |
| 190 | enhancement | Fellhammer Siege-host | Bastion Plate | 1 | in part | T12 | M163 |
| 191 | enhancement | Fellhammer Siege-host | Iron Artifice | 1 | read block missing | G2 | M163 |
| 192 | enhancement | Fellhammer Siege-host | Ironbound Enmity | 1 | read block missing | C4 | M163 |
| 193 | enhancement | Fellhammer Siege-host | Warp Tracer | 1 | in part | G4 | M163 |
| 194 | enhancement | Huron's Marauders | Dread Reputation | 1 | in part | T5 K2 C3 | M163 |
| 195 | enhancement | Huron's Marauders | Eager for Bloodshed | 1 | in part | G1 | M163 |
| 196 | enhancement | Huron's Marauders | Raid Leader | 1 | not at all | C3 G4 | M163 |
| 197 | enhancement | Huron's Marauders | Voice of the Tyrant | 1 | not at all | G6 | M163 |
| 198 | enhancement | Murdertalon Raiders | Pact of Cursed Pinions | 1 | whole | none | M162 |
| 199 | enhancement | Murdertalon Raiders | Shadowcowl Talisman | 1 | not at all | none | M162 |
| 200 | enhancement | Nightmare Hunt | Greyveil Hex | 1 | in part | C4 G4 | M162 |
| 201 | enhancement | Nightmare Hunt | Sorrowscent Vulture | 1 | read block missing | G1 | M162 |
| 202 | enhancement | Nightmare Hunt | Terrorglut Parasite | 1 | in part | K2 | M162 |
| 203 | enhancement | Nightmare Hunt | Warp-fuelled Thrusters | 1 | in part | R1 | M162 |
| 204 | enhancement | Pactbound Zealots | Eye of Tzeentch | 1 | in part | T11 C10 | M162 |
| 205 | enhancement | Pactbound Zealots | Intoxicating Elixir | 1 | in part | T11 T1 | M162 |
| 206 | enhancement | Pactbound Zealots | Orbs of Unlife | 1 | in part | K2 T11 C10 | M162 |
| 207 | enhancement | Pactbound Zealots | Talisman of Burning Blood | 1 | in part | T11 G5 | M162 |
| 208 | enhancement | Renegade Raiders | Despot's Claim | 1 | in part | C10 C5 | M162 |
| 209 | enhancement | Renegade Raiders | Dread Reaver | 1 | in part | C5 | M162 |
| 210 | enhancement | Renegade Raiders | Mark of the Hound | 1 | read block missing | G1 | M162 |
| 211 | enhancement | Renegade Raiders | Tyrant's Lash | 1 | in part | none | M162 |
| 212 | enhancement | Renegade Warband | Empyric Symbiote | 1 | whole | M1 | M162 |
| 213 | enhancement | Renegade Warband | Eyes of the Hunter | 1 | whole | none | M162 |
| 214 | enhancement | Renegade Warband | Fratricidal Trophies | 1 | in part | C3 | M162 |
| 215 | enhancement | Renegade Warband | Weaponised Hatred | 1 | in part | T4 | M162 |
| 216 | enhancement | Soulforged Warpack | Forge's Blessing | 1 | in part | W1 | M163 |
| 217 | enhancement | Soulforged Warpack | Invigorated Mechatendrils | 1 | not at all | none | M163 |
| 218 | enhancement | Soulforged Warpack | Soul Harvester | 1 | in part | T4 | M163 |
| 219 | enhancement | Soulforged Warpack | Tempting Addendum | 1 | in part | T11 | M163 |
| 220 | enhancement | Warpstrike Champions | Akshur's Binding Runes | 1 | not at all | R2 | M163 |
| 221 | enhancement | Warpstrike Champions | Eye of the Warp | 1 | in part | T5 | M163 |
| 222 | enhancement | Warpstrike Champions | Infernal Fulgurite | 1 | in part | S2 | M163 |
| 223 | enhancement | Warpstrike Champions | Tzagulla | 1 | read block missing | T5 | M163 |
| 224 | stratagem | Chaos Cult | CHOSEN FOR GLORY | 1 | in part | T11 | M163 |
| 225 | stratagem | Chaos Cult | CRAZED FOCUS | 1 | in part | T11 | M163 |
| 226 | stratagem | Chaos Cult | INFERNAL SACRIFICE | 1 | in part | T11 | M163 |
| 227 | stratagem | Chaos Cult | MORTAL THRALLS | 1 | in part | L6 | M168 |
| 228 | stratagem | Chaos Cult | RECKLESS HASTE | 1 | whole | none | M163 |
| 229 | stratagem | Chaos Cult | SELFLESS DEMISE | 1 | in part | T3 | M163 |
| 230 | stratagem | Creations of Bile | AUTOSTIMULANTS | 1 | whole | none | M163 |
| 231 | stratagem | Creations of Bile | DELAYED MUTATIONS | 1 | in part | G6 | M163 |
| 232 | stratagem | Creations of Bile | DIABOLIC REGENERATION | 1 | in part | C6 K3 | M163 |
| 233 | stratagem | Creations of Bile | MASTERS ARE WATCHING | 1 | in part | T13 C6 | M163 |
| 234 | stratagem | Creations of Bile | MONSTROUS VISAGES | 1 | whole | none | M163 |
| 235 | stratagem | Creations of Bile | SPECIMENS FOR THE SPIDER | 1 | in part | T1 T2 K2 | M163 |
| 236 | stratagem | Cult of the Arkifane | BALEFIRE BOON | 1 | whole | none | M163 |
| 237 | stratagem | Cult of the Arkifane | BIOMECHANOID REGENERATION | 1 | in part | K3 C6 | M163 |
| 238 | stratagem | Cult of the Arkifane | FORGE-FIRE SURGE | 1 | read block missing | T7 C6 | M163 |
| 239 | stratagem | Cult of the Arkifane | SOUL-TALLY OFFERING | 1 | in part | none | M163 |
| 240 | stratagem | Cult of the Arkifane | TOUCH OF THE ARKIFANE | 1 | in part | T11 | M163 |
| 241 | stratagem | Cult of the Arkifane | UNHOLY FORTITUDE | 1 | whole | none | M163 |
| 242 | stratagem | Deceptors | COILS OF DECEPTION | 1 | read block missing | T7 | M163 |
| 243 | stratagem | Deceptors | DETONATOR | 1 | in part | T4 G5 | M163 |
| 244 | stratagem | Deceptors | FROM ALL SIDES | 1 | in part | C3 | M163 |
| 245 | stratagem | Deceptors | PICK THEM OFF | 1 | read block missing | C1 | M163 |
| 246 | stratagem | Deceptors | RELENTLESS PURSUIT | 1 | whole | none | M163 |
| 247 | stratagem | Deceptors | SCRAMBLED COORDINATES | 1 | in part | T9 R3 | M163 |
| 248 | stratagem | Devotees of Destruction | RUINATION’S BOUNTY | 1 | in part | T11 | M162 |
| 249 | stratagem | Devotees of Destruction | SNARE OF FIRE | 1 | in part | M4 | M162 |
| 250 | stratagem | Devotees of Destruction | UNDYING HATRED | 1 | in part | C9 | M162 |
| 251 | stratagem | Dread Talons | BLOODY EXAMPLE | 1 | in part | T2 K2 | M162 |
| 252 | stratagem | Dread Talons | DEPTHLESS CRUELTY | 1 | read block missing | C1 C2 | M162 |
| 253 | stratagem | Dread Talons | MERCILESS PURSUIT | 1 | in part | L2 | M168 |
| 254 | stratagem | Dread Talons | PITILESS HUNTERS | 1 | read block missing | C1 C2 | M162 |
| 255 | stratagem | Dread Talons | RELENTLESS TERROR | 1 | read block missing | T7 | M162 |
| 256 | stratagem | Dread Talons | SCREAMING DESCENT | 1 | in part | T9 R2 G4 | M162 |
| 257 | stratagem | Fellhammer Siege-host | BRUTAL ATTRITION | 1 | in part | K1 | M163 |
| 258 | stratagem | Fellhammer Siege-host | PERSISTENT ASSAILANTS | 1 | in part | C1 C3 | M163 |
| 259 | stratagem | Fellhammer Siege-host | PITILESS CANNONADE | 1 | in part | C1 | M163 |
| 260 | stratagem | Fellhammer Siege-host | POINT-BLANK DESTRUCTION | 1 | in part | G2 | M163 |
| 261 | stratagem | Fellhammer Siege-host | SIEGECRAFT | 1 | in part | T6 | M163 |
| 262 | stratagem | Fellhammer Siege-host | STEADFAST DETERMINATION | 1 | whole | none | M163 |
| 263 | stratagem | Huron's Marauders | AT THE TYRANT’S COMMAND | 1 | whole | none | M163 |
| 264 | stratagem | Huron's Marauders | ENCIRCLING SURGE | 1 | in part | R1 C5 | M163 |
| 265 | stratagem | Huron's Marauders | HARDENED KILLERS | 1 | in part | D1 | M163 |
| 266 | stratagem | Huron's Marauders | REAVERS’ FLURRY | 1 | in part | C3 | M163 |
| 267 | stratagem | Huron's Marauders | SEIZE THE PRIZE | 1 | in part | T7 M1 | M163 |
| 268 | stratagem | Huron's Marauders | TO THE FAVOURED THE SPOILS | 1 | in part | M3 | M163 |
| 269 | stratagem | Murdertalon Raiders | PLUNGING TALONS | 1 | in part | C3 | M162 |
| 270 | stratagem | Murdertalon Raiders | RAKING PASS | 1 | in part | T7 | M162 |
| 271 | stratagem | Murdertalon Raiders | WARP-TWISTED TERRORS | 1 | in part | T12 | M162 |
| 272 | stratagem | Nightmare Hunt | HORRIFIC INCURSION | 1 | in part | C3 | M162 |
| 273 | stratagem | Nightmare Hunt | MALICIOUS SURGE | 1 | whole | none | M162 |
| 274 | stratagem | Nightmare Hunt | PREY ON THE WEAK | 1 | read block missing | C1 C2 | M162 |
| 275 | stratagem | Nightmare Hunt | RELENTLESS TERROR | 1 | read block missing | T7 | M162 |
| 276 | stratagem | Nightmare Hunt | SADISTIC DISPLAY | 1 | in part | T2 K2 | M162 |
| 277 | stratagem | Nightmare Hunt | TALONS SUNK DEEP | 1 | read block missing | C1 C2 | M162 |
| 278 | stratagem | Pactbound Zealots | ETERNAL HATE | 1 | whole | T13 C6 | M162 |
| 279 | stratagem | Pactbound Zealots | EYE OF THE GODS | 1 | in part | T2 G5 | M162 |
| 280 | stratagem | Pactbound Zealots | FESTERING MIASMA | 1 | in part | C6 G4 | M162 |
| 281 | stratagem | Pactbound Zealots | PROFANE ZEAL | 1 | whole | U1 | M162 |
| 282 | stratagem | Pactbound Zealots | SKINSHIFT | 1 | in part | C6 C1 K3 | M162 |
| 283 | stratagem | Pactbound Zealots | TORPEFYING REFRAIN | 1 | read block missing | C6 | M162 |
| 284 | stratagem | Renegade Raiders | OPPORTUNISTIC RAIDERS | 1 | in part | M4 | M162 |
| 285 | stratagem | Renegade Raiders | REAVERS’ HASTE | 1 | in part | C4 | M162 |
| 286 | stratagem | Renegade Raiders | RUINOUS RAID | 1 | in part | C3 | M162 |
| 287 | stratagem | Renegade Raiders | SCOUR AND SEIZE | 1 | read block missing | G2 | M162 |
| 288 | stratagem | Renegade Raiders | UNFAILINGLY OBDURATE | 1 | whole | none | M162 |
| 289 | stratagem | Renegade Raiders | WARPCHARGED ENGINES | 1 | in part | M1 | M162 |
| 290 | stratagem | Renegade Warband | CORRUPTED MUNITIONS | 1 | in part | none | M162 |
| 291 | stratagem | Renegade Warband | NEVER OUTGUNNED | 1 | in part | none | M162 |
| 292 | stratagem | Renegade Warband | REAVERS’ REACTION | 1 | in part | T12 | M162 |
| 293 | stratagem | Renegade Warband | RENEGADE CLAIM | 1 | in part | O1 | M162 |
| 294 | stratagem | Renegade Warband | UNDYING HATRED | 1 | in part | none | M162 |
| 295 | stratagem | Renegade Warband | VENGEFUL DESTRUCTION | 1 | whole | none | M162 |
| 296 | stratagem | Soulforged Warpack | DAEMONIC POSSESSION | 1 | whole | none | M163 |
| 297 | stratagem | Soulforged Warpack | DESPERATE PLEDGE | 1 | in part | T11 | M163 |
| 298 | stratagem | Soulforged Warpack | FEEDING FRENZY | 1 | in part | T7 M6 C2 | M163 |
| 299 | stratagem | Soulforged Warpack | GLUT OF SOULS | 1 | in part | T11 T2 K3 | M163 |
| 300 | stratagem | Soulforged Warpack | PREDATORY PURSUIT | 1 | in part | M4 | M163 |
| 301 | stratagem | Soulforged Warpack | UNSTOPPABLE RAMPAGE | 1 | in part | M2 | M163 |
| 302 | stratagem | Warpstrike Champions | ARMOUR OF CORRUPTION | 1 | in part | S2 | M163 |
| 303 | stratagem | Warpstrike Champions | EMPYRIC DISLOCATION | 1 | in part | S2 | M163 |
| 304 | stratagem | Warpstrike Champions | PORTAL OF SPITE | 1 | in part | C3 | M163 |
| 305 | stratagem | Warpstrike Champions | SIEGEBREAKER STRIKE | 1 | in part | C3 | M163 |
| 306 | stratagem | Warpstrike Champions | WARP FLICKER | 1 | whole | none | M163 |
| 307 | stratagem | Warpstrike Champions | WARP-TAINTED | 1 | in part | O1 | M163 |
| 308 | datasheet ability |  | Agent of Discord (Aura) | 1 | in part | S1 | M164 |
| 309 | datasheet ability |  | Airborne Predator | 1 | in part | none | M164 |
| 310 | datasheet ability |  | Architect of Ruin | 1 | in part | W4 T12 | M164 |
| 311 | datasheet ability |  | Ascended Daemon | 1 | in part | none | M164 |
| 312 | datasheet ability |  | Attached Unit | 1 | not at all | U2 | M164 |
| 313 | datasheet ability |  | Attached Unit | 1 | not at all | U2 | M164 |
| 314 | datasheet ability |  | Bestial Raiders | 1 | not at all | R2 | M164 |
| 315 | datasheet ability |  | Blood Surge | 1 | in part | M3 C2 | M164 |
| 316 | datasheet ability |  | Bringers of Change | 1 | in part | C4 | M164 |
| 317 | datasheet ability |  | Brutal Example | 1 | in part | S2 K5 C8 | M164 |
| 318 | datasheet ability |  | Brutal Raider | 1 | in part | T6 | M164 |
| 319 | datasheet ability |  | Chirurgeon | 1 | in part | L8 | M168 |
| 320 | datasheet ability |  | Chosen Marauders | 1 | whole | none | M164 |
| 321 | datasheet ability |  | Corrupt Machine Spirits | 1 | whole | none | M164 |
| 322 | datasheet ability |  | Cruel Hunter | 1 | in part | M5 | M164 |
| 323 | datasheet ability |  | Crushing Charge | 1 | in part | T6 K1 | M164 |
| 324 | datasheet ability |  | Cursed Flames | 1 | in part | none | M164 |
| 325 | datasheet ability |  | Daemonforge | 1 | whole | none | M164 |
| 326 | datasheet ability |  | Daemonic Destruction | 1 | in part | T6 K1 | M164 |
| 327 | datasheet ability |  | Daemonic Ordnance | 1 | read block missing | G2 | M164 |
| 328 | datasheet ability |  | Daemonkin (Psychic) | 1 | read block missing | M1 | M164 |
| 329 | datasheet ability |  | Damaged: 1-4 wounds remaining | 4 | whole | none | M164 |
| 330 | datasheet ability |  | Damaged: 1-6 wounds remaining | 1 | whole | none | M164 |
| 331 | datasheet ability |  | Dark Ascension (Aura) | 1 | in part | T11 | M164 |
| 332 | datasheet ability |  | Dark Blessing (Aura) | 1 | in part | none | M164 |
| 333 | datasheet ability |  | Dark Destiny | 1 | in part | T11 | M164 |
| 334 | datasheet ability |  | Dark Ritual | 1 | in part | C8 | M164 |
| 335 | datasheet ability |  | Dark Zealotry | 1 | in part | C8 | M164 |
| 336 | datasheet ability |  | Death Hex (Psychic) | 1 | in part | K6 W1 D1 | M164 |
| 337 | datasheet ability |  | Demagogue | 1 | in part | C2 | M164 |
| 338 | datasheet ability |  | Devoted to Destruction | 1 | in part | C8 | M164 |
| 339 | datasheet ability |  | Enhanced Warriors | 1 | in part | W3 C11 | M164 |
| 340 | datasheet ability |  | Enrage Machine Spirits | 1 | whole | none | M164 |
| 341 | datasheet ability |  | Faithful Flock | 1 | whole | C8 | M164 |
| 342 | datasheet ability |  | Fearsome (Aura) | 1 | in part | W2 | M164 |
| 343 | datasheet ability |  | Fiery Faith | 1 | in part | T10 | M164 |
| 344 | datasheet ability |  | Fleet Command | 1 | in part | C11 | M164 |
| 345 | datasheet ability |  | Flying Horror | 1 | in part | L3 | M168 |
| 346 | datasheet ability |  | For the Dark Gods | 1 | in part | O1 C4 | M164 |
| 347 | datasheet ability |  | Formidably Resilient | 1 | read block missing | G5 | M164 |
| 348 | datasheet ability |  | Gift of Chaos (Psychic) | 1 | in part | T1 C9 | M164 |
| 349 | datasheet ability |  | Gift of Chaos (Psychic) | 1 | in part | T1 C9 | M164 |
| 350 | datasheet ability |  | Guns Blazing | 1 | in part | L2 | M168 |
| 351 | datasheet ability |  | Hamadrya’s Knowledge (Psychic) | 1 | in part | M4 | M164 |
| 352 | datasheet ability |  | Head Taker | 1 | in part | T6 K1 | M164 |
| 353 | datasheet ability |  | Headlong Destruction | 1 | whole | C9 | M164 |
| 354 | datasheet ability |  | Herald of the Apocalypse (Aura) | 1 | in part | T8 C1 | M164 |
| 355 | datasheet ability |  | Howling Horde | 1 | in part | M3 | M164 |
| 356 | datasheet ability |  | Indentured Daemon Engines | 1 | in part | G1 C7 | M164 |
| 357 | datasheet ability |  | Infused with the Blessings of Nurgle | 1 | in part | W4 X4 D1 | M164 |
| 358 | datasheet ability |  | Lord of Badab (Aura) | 1 | whole | C2 | M164 |
| 359 | datasheet ability |  | Lord of Chaos | 1 | in part | G1 C7 | M164 |
| 360 | datasheet ability |  | Malign Sacrifice | 1 | in part | K5 C8 | M164 |
| 361 | datasheet ability |  | Marked by the Dark Gods | 1 | in part | none | M164 |
| 362 | datasheet ability |  | Master of Mechanisms | 1 | in part | W1 K3 | M164 |
| 363 | datasheet ability |  | Mind-breaking Mutations (Aura) | 1 | in part | W2 | M164 |
| 364 | datasheet ability |  | Murderous Charge | 1 | read block missing | C3 | M164 |
| 365 | datasheet ability |  | Mutated Bodyguard | 1 | in part | C8 W3 | M164 |
| 366 | datasheet ability |  | Pack Leader / Warptime (Psychic) | 2 | in part | none | M164 |
| 367 | datasheet ability |  | Plunder | 1 | in part | T12 | M164 |
| 368 | datasheet ability |  | Prescience (Psychic) | 1 | whole | none | M164 |
| 369 | datasheet ability |  | Raider's Due | 1 | in part | T6 C4 | M164 |
| 370 | datasheet ability |  | Rapid Assault | 1 | read block missing | C3 | M164 |
| 371 | datasheet ability |  | Reorder Reality | 1 | in part | W1 G2 T12 | M164 |
| 372 | datasheet ability |  | Sacrificial Dagger | 1 | whole | C9 | M164 |
| 373 | datasheet ability |  | Scuttling Walker | 1 | in part | M2 | M164 |
| 374 | datasheet ability |  | Self-repair | 1 | in part | K3 | M164 |
| 375 | datasheet ability |  | Siege Crawler | 1 | in part | M1 | M164 |
| 376 | datasheet ability |  | Skulking Nightmare | 1 | in part | G1 C7 | M164 |
| 377 | datasheet ability |  | Soul Eater | 1 | in part | T2 | M164 |
| 378 | datasheet ability |  | Spirit Thief | 1 | whole | none | M164 |
| 379 | datasheet ability |  | Surgeon Acolyte | 1 | in part | C8 | M164 |
| 380 | datasheet ability |  | Terrifying Assault | 1 | in part | K2 | M164 |
| 381 | datasheet ability |  | Terrifying Crescendo | 1 | in part | W1 D1 | M164 |
| 382 | datasheet ability |  | The Warmaster | 1 | in part | X4 T10 | M164 |
| 383 | datasheet ability |  | Trophy Taker | 1 | read block missing | T2 | M164 |
| 384 | datasheet ability |  | Trophy Takers | 1 | in part | T2 C2 | M164 |
| 385 | datasheet ability |  | Twisted Defence Force | 1 | in part | C4 G3 | M164 |
| 386 | datasheet ability |  | Unholy Bloodshed | 1 | whole | none | M164 |
| 387 | datasheet ability |  | Unholy Mechanisms (Aura) | 1 | whole | none | M164 |
| 388 | datasheet ability |  | Visions of Suffering (Psychic) | 1 | read block missing | C1 | M164 |
| 389 | datasheet ability |  | Warp Rift Firepower | 1 | read block missing | G2 | M164 |
| 390 | datasheet ability |  | Warp Strike | 1 | in part | R1 T2 | M164 |
| 391 | datasheet ability |  | Warp-sighted Butcher | 1 | read block missing | C1 | M164 |
| 392 | datasheet ability |  | Warpsmith | 1 | in part | G1 C7 | M164 |
| 393 | wargear ability |  | Choice Samples | 1 | in part | K3 C1 C8 | M164 |
| 394 | wargear ability |  | Leader | 1 | in part | X3 | M164 |
| 550 | datasheet ability |  | Assault Ramp | 1 | not measured | none | M164 |
| 551 | datasheet ability |  | Annihilator | 1 | not measured | none | M164 |
| 552 | datasheet ability |  | Destructor | 1 | not measured | none | M164 |
| 553 | datasheet ability |  | Malevolent Locus (Aura) | 1 | not measured | none | M164 |
| 554 | datasheet ability |  | Malign Cover | 1 | not measured | L12 | M168 |
| 555 | datasheet ability |  | Siege Shield | 1 | not measured | L11 | M168 |
| 556 | army rule |  | Fortification | 1 | not measured | L13 | M168 |

## Tyranids

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 395 | army rule |  | Bio-minefield | 1 | not at all | M6 | M166 |
| 396 | army rule |  | Chitinous Horrors (Aura) | 1 | read block missing | W2 G5 | M166 |
| 397 | army rule |  | Crucible | 1 | not at all | X2 | none |
| 398 | army rule |  | Feeder Tendrils | 1 | read block missing | T2 | M166 |
| 399 | army rule |  | Floating Death | 1 | in part | T12 K5 K6 | M166 |
| 400 | army rule |  | Protean Purpose | 2 | in part | G6 | M166 |
| 401 | army rule |  | Shadow in the Warp | 1 | whole | X3 | M166 |
| 402 | army rule |  | Singular Purpose | 1 | in part | C4 | M166 |
| 403 | army rule |  | Sustained Hits | 2 | in part | X3 | M166 |
| 404 | detachment rule | Ambush Predators | Deep Strike | 1 | in part | X3 | M165 |
| 405 | detachment rule | Ambush Predators | Mindhunger | 1 | in part | G1 | M165 |
| 406 | detachment rule | Assimilation Swarm | Feed the Swarm | 1 | in part | K3 W1 C6 | M165 |
| 407 | detachment rule | Crusher Stampede | Enraged Behemoths | 1 | in part | C1 C2 | M165 |
| 408 | detachment rule | Subterranean Assault | Keywords | 1 | in part | U2 | M165 |
| 409 | detachment rule | Subterranean Assault | Surprise Assault | 1 | in part | L5 | M168 |
| 410 | detachment rule | Synaptic Nexus | Synaptic Imperitives | 1 | in part | F2 M1 C7 | M165 |
| 411 | detachment rule | Talons of the Norn Queen | Higher Imperatives | 1 | not at all | G6 | M165 |
| 412 | detachment rule | Unending Swarm | Insurmountable Odds | 1 | in part | M3 | M165 |
| 413 | detachment rule | Vanguard Onslaught | Questing Tendrils | 1 | not at all | none | M165 |
| 414 | detachment rule | Vanguard Onslaught | Vanguard Prime | 1 | not at all | U2 G6 | M165 |
| 415 | detachment rule | Warrior Bioform Onslaught | Leader-beasts | 1 | not at all | U2 | M165 |
| 416 | enhancement | Ambush Predators | Cryptophotaic Camouflage | 1 | not at all | G5 | M165 |
| 417 | enhancement | Ambush Predators | Encircling Horrors | 1 | whole | M4 | M165 |
| 418 | enhancement | Assimilation Swarm | Biophagic Flow (Aura) | 1 | not at all | G5 | M165 |
| 419 | enhancement | Assimilation Swarm | Instinctive Defense | 1 | in part | S2 C7 | M165 |
| 420 | enhancement | Assimilation Swarm | Parasitic Biomorphology | 1 | in part | T2 C7 | M165 |
| 421 | enhancement | Assimilation Swarm | Regenerating Monstrosity | 1 | not at all | G6 | M165 |
| 422 | enhancement | Crusher Stampede | Enraged Reserves | 1 | in part | T13 | M165 |
| 423 | enhancement | Crusher Stampede | Monstrous Nemesis | 1 | in part | none | M165 |
| 424 | enhancement | Crusher Stampede | Null Nodules | 1 | in part | G3 C9 | M165 |
| 425 | enhancement | Crusher Stampede | Ominous Presence | 1 | not at all | none | M165 |
| 426 | enhancement | Subterranean Assault | Synaptic Strategy | 1 | in part | S2 | M165 |
| 427 | enhancement | Subterranean Assault | Tremor Senses | 1 | whole | none | M165 |
| 428 | enhancement | Subterranean Assault | Trygon Prime | 1 | whole | none | M165 |
| 429 | enhancement | Subterranean Assault | Vanguard Intellect | 1 | not at all | R2 | M165 |
| 430 | enhancement | Synaptic Nexus | Power of the Hive Mind | 1 | in part | C9 | M165 |
| 431 | enhancement | Synaptic Nexus | Psychostatic Disruption (Aura) | 1 | in part | R3 | M165 |
| 432 | enhancement | Synaptic Nexus | Synaptic Control | 1 | in part | none | M165 |
| 433 | enhancement | Synaptic Nexus | The Dirgeheart of Kharis (Aura) | 1 | in part | W2 | M165 |
| 434 | enhancement | Talons of the Norn Queen | Destabilising Predation | 1 | in part | G2 | M165 |
| 435 | enhancement | Talons of the Norn Queen | Synaptoprescience | 1 | not at all | none | M165 |
| 436 | enhancement | Unending Swarm | Adrenalised Onslaught | 1 | not at all | M5 | M165 |
| 437 | enhancement | Unending Swarm | Naturalised Camoflage | 1 | in part | W1 | M165 |
| 438 | enhancement | Unending Swarm | Piercing Talons | 1 | read block missing | G5 | M165 |
| 439 | enhancement | Unending Swarm | Relentless Hunger | 1 | in part | none | M165 |
| 440 | enhancement | Vanguard Onslaught | Chameleonic | 1 | in part | none | M165 |
| 441 | enhancement | Vanguard Onslaught | Hunting Grounds | 1 | in part | T5 | M165 |
| 442 | enhancement | Vanguard Onslaught | Neuronode | 1 | in part | none | M165 |
| 443 | enhancement | Vanguard Onslaught | Stalker | 1 | in part | T12 | M165 |
| 444 | enhancement | Warrior Bioform Onslaught | Elevated Might | 1 | in part | none | M165 |
| 445 | enhancement | Warrior Bioform Onslaught | Ocular Adaptation | 1 | in part | none | M165 |
| 446 | stratagem | Ambush Predators | COUNTERPREDATION | 1 | in part | C9 | M165 |
| 447 | stratagem | Ambush Predators | HYPERSENSORY ADAPTATIONS | 1 | in part | G5 W1 | M165 |
| 448 | stratagem | Ambush Predators | SCANNER GHEIST | 1 | in part | R1 | M165 |
| 449 | stratagem | Assimilation Swarm | ABLATIVE CARAPACE | 1 | read block missing | C4 | M165 |
| 450 | stratagem | Assimilation Swarm | BROODGUARD IMPULSE | 1 | in part | T3 | M165 |
| 451 | stratagem | Assimilation Swarm | RAPACIOUS HUNGER | 1 | in part | T2 G6 C6 | M165 |
| 452 | stratagem | Assimilation Swarm | RECLAIM BIOMASS | 1 | in part | T3 G6 | M165 |
| 453 | stratagem | Assimilation Swarm | SECURE BIOMASS | 1 | in part | C6 | M165 |
| 454 | stratagem | Assimilation Swarm | TYRANNOFORMED | 1 | in part | O1 | M165 |
| 455 | stratagem | Crusher Stampede | CORROSIVE VISCERA | 1 | in part | T3 G5 | M165 |
| 456 | stratagem | Crusher Stampede | MASSIVE IMPACT | 1 | in part | T6 K1 | M165 |
| 457 | stratagem | Crusher Stampede | RAMPAGING MONSTROSITIES | 1 | whole | none | M165 |
| 458 | stratagem | Crusher Stampede | SAVAGE ROAR | 1 | in part | W1 K4 | M165 |
| 459 | stratagem | Crusher Stampede | SWARM-GUIDED SALVOES | 1 | in part | none | M165 |
| 460 | stratagem | Crusher Stampede | UNTRAMMELLED FEROCITY | 1 | in part | M2 | M165 |
| 461 | stratagem | Subterranean Assault | ADAPTIVE OPTIMISATION | 1 | whole | none | M165 |
| 462 | stratagem | Subterranean Assault | ENFILADING EMERGENCE | 1 | in part | C3 D1 | M165 |
| 463 | stratagem | Subterranean Assault | REPLENISHING SWARMS | 1 | in part | L5 | M168 |
| 464 | stratagem | Subterranean Assault | RETREAT BELOW | 1 | read block missing | R1 | M165 |
| 465 | stratagem | Subterranean Assault | SWARMING ASSAULT | 1 | in part | C3 C7 | M165 |
| 466 | stratagem | Subterranean Assault | TUNNEL NETWORK | 1 | in part | L5 | M168 |
| 467 | stratagem | Synaptic Nexus | IMPERATIVE DOMINANCE | 1 | in part | G6 | M165 |
| 468 | stratagem | Synaptic Nexus | IRRESISTIBLE WILL | 1 | in part | C7 W1 | M165 |
| 469 | stratagem | Synaptic Nexus | OVERRIDE INSTINCTS | 1 | in part | C3 | M165 |
| 470 | stratagem | Synaptic Nexus | REINFORCED HIVE NODE | 1 | whole | none | M165 |
| 471 | stratagem | Synaptic Nexus | SYNAPTIC CHANNELLING | 1 | in part | G6 | M165 |
| 472 | stratagem | Synaptic Nexus | THE SMOTHERING SHADOW | 1 | in part | T10 K1 | M165 |
| 473 | stratagem | Talons of the Norn Queen | CATALYTIC BIOFORTIFICATION | 1 | in part | T12 G3 | M165 |
| 474 | stratagem | Talons of the Norn Queen | LESSER PREY | 1 | whole | none | M165 |
| 475 | stratagem | Talons of the Norn Queen | TANGLESTRIKE ROUNDS | 1 | in part | W4 | M165 |
| 476 | stratagem | Unending Swarm | BOUNDING ADVANCE | 1 | in part | M1 | M165 |
| 477 | stratagem | Unending Swarm | PRESERVATION IMPERATIVE | 1 | in part | L4 | M168 |
| 478 | stratagem | Unending Swarm | SWARMING MASSES | 1 | in part | C8 | M165 |
| 479 | stratagem | Unending Swarm | SYNAPTIC GOADING | 1 | in part | M3 C7 | M165 |
| 480 | stratagem | Unending Swarm | TEEMING MASSES | 1 | whole | none | M165 |
| 481 | stratagem | Unending Swarm | UNENDING WAVES | 1 | in part | L1 | M168 |
| 482 | stratagem | Vanguard Onslaught | ASSASSIN BEASTS | 1 | read block missing | G2 | M165 |
| 483 | stratagem | Vanguard Onslaught | HYPERSENSORY SCILLIA | 1 | in part | S3 | M165 |
| 484 | stratagem | Vanguard Onslaught | INVISIBLE HUNTER | 1 | in part | R1 S3 | M165 |
| 485 | stratagem | Vanguard Onslaught | SEEDED BROODS | 1 | in part | R2 S3 | M165 |
| 486 | stratagem | Vanguard Onslaught | SURPRISE ASSAULT | 1 | in part | W1 K4 | M165 |
| 487 | stratagem | Vanguard Onslaught | UNSEEN LURKERS | 1 | in part | G4 | M165 |
| 488 | stratagem | Warrior Bioform Onslaught | ALIEN PHYSIOLOGY | 1 | in part | C9 | M165 |
| 489 | stratagem | Warrior Bioform Onslaught | PARASITIC PAYLOAD | 1 | read block missing | none | M165 |
| 490 | stratagem | Warrior Bioform Onslaught | SYNAPTIC MICRONODES | 1 | in part | O1 | M165 |
| 491 | datasheet ability |  | Adaptable Predators | 1 | whole | none | M166 |
| 492 | datasheet ability |  | Adaptive Instincts (Once per turn, per unit) | 1 | in part | T12 | M166 |
| 493 | datasheet ability |  | Aerial Seeding | 1 | not at all | R2 | M166 |
| 494 | datasheet ability |  | Aggressive Leader‑beast | 1 | in part | M3 | M166 |
| 495 | datasheet ability |  | Airborne Predator | 1 | in part | none | M166 |
| 496 | datasheet ability |  | Alpha Invader | 1 | whole | none | M166 |
| 497 | datasheet ability |  | Alpha Leader | 1 | whole | none | M166 |
| 498 | datasheet ability |  | Alpha Warrior | 2 | whole | none | M166 |
| 499 | datasheet ability |  | Alpha Warrior | 1 | whole | none | M166 |
| 500 | datasheet ability |  | Bio-stimulus | 1 | in part | C11 | M166 |
| 501 | datasheet ability |  | Blistering Assault | 1 | in part | M3 | M166 |
| 502 | datasheet ability |  | Bounding Leap / Murderlust | 2 | whole | none | M166 |
| 503 | datasheet ability |  | Brood Progenitor (Aura, Psychic) | 1 | whole | none | M166 |
| 504 | datasheet ability |  | Burning Spray | 1 | read block missing | G4 | M166 |
| 505 | datasheet ability |  | Damaged: 1-4 Wounds Remaining | 2 | whole | none | M166 |
| 506 | datasheet ability |  | Damaged: 1-5 Wounds Remaining / Damaged: 1-5 wounds remaining | 13 | whole | none | M166 |
| 507 | datasheet ability |  | Death Blow | 1 | in part | T13 | M166 |
| 508 | datasheet ability |  | Death From Below | 1 | in part | R1 | M166 |
| 509 | datasheet ability |  | Defensive Stance | 1 | in part | S2 C4 | M166 |
| 510 | datasheet ability |  | Disruption Bombardment | 1 | in part | W4 D1 M1 | M166 |
| 511 | datasheet ability |  | Domination of the Hive Mind (Aura) | 1 | whole | G6 | M166 |
| 512 | datasheet ability |  | Encephalic Diffusion (Aura, Psychic) | 1 | read block missing | W2 C1 | M166 |
| 513 | datasheet ability |  | Fear of the Unseen (Aura) | 1 | in part | W2 T8 C1 | M166 |
| 514 | datasheet ability |  | Feeder Tendrils | 1 | read block missing | T2 | M166 |
| 515 | datasheet ability |  | Feeding Frenzy | 1 | in part | C1 | M166 |
| 516 | datasheet ability |  | Foul Spores (Aura) | 1 | in part | none | M166 |
| 517 | datasheet ability |  | Grasping Tendrils | 1 | read block missing | T7 M6 | M166 |
| 518 | datasheet ability |  | Grisly Spectacle | 1 | in part | T1 T2 K2 | M166 |
| 519 | datasheet ability |  | Harpoon Barbs | 1 | in part | T7 K6 | M166 |
| 520 | datasheet ability |  | Hive Commander | 1 | whole | none | M166 |
| 521 | datasheet ability |  | Hunter Organism | 1 | not at all | X3 | M166 |
| 522 | datasheet ability |  | Hypersensory Array | 1 | in part | S2 | M166 |
| 523 | datasheet ability |  | Hypertoxic Miasma (Aura) / Xirat’p’s Sorcerous Barrages (Psychic) | 2 | in part | K2 | M166 |
| 524 | datasheet ability |  | Hypnotic Gaze (Psychic) | 1 | whole | W1 | M166 |
| 525 | datasheet ability |  | It Itches! | 1 | whole | C7 | M166 |
| 526 | datasheet ability |  | Malign Presence (Aura) | 1 | in part | S1 | M166 |
| 527 | datasheet ability |  | Neural Disruption | 1 | whole | none | M166 |
| 528 | datasheet ability |  | Neurocytes | 1 | in part | C7 | M166 |
| 529 | datasheet ability |  | Neuroloids | 1 | in part | G6 | M166 |
| 530 | datasheet ability |  | Node Lash (Psychic) | 1 | read block missing | C2 | M166 |
| 531 | datasheet ability |  | Parasitic Infection | 1 | in part | L1 | M168 |
| 532 | datasheet ability |  | Paroxysm (Psychic) | 1 | whole | W1 K6 | M166 |
| 533 | datasheet ability |  | Pheromone Trail | 1 | in part | S2 | M166 |
| 534 | datasheet ability |  | Pouncing Leap | 1 | in part | S2 | M166 |
| 535 | datasheet ability |  | Psychic Terror (Psychic) | 1 | in part | G6 | M166 |
| 536 | datasheet ability |  | Psychological Saboteur (Aura) | 1 | in part | W2 C2 | M166 |
| 537 | datasheet ability |  | Seed Spore Mines | 1 | in part | L1 | M168 |
| 538 | datasheet ability |  | Spawn Termagants | 1 | in part | K3 W1 | M166 |
| 539 | datasheet ability |  | Spirit Leech (Aura, Psychic) | 1 | in part | T10 C8 K3 | M166 |
| 540 | datasheet ability |  | Spore Mine Cysts | 1 | in part | L1 K1 | M168 |
| 541 | datasheet ability |  | Subterranean Hunter | 1 | in part | R1 | M166 |
| 542 | datasheet ability |  | Subterranean Tunnels | 1 | in part | R2 T5 G4 | M166 |
| 543 | datasheet ability |  | Swallow Whole | 1 | not at all | G5 C9 T2 K3 | M166 |
| 544 | datasheet ability |  | Symbiotic Targeting | 1 | whole | none | M166 |
| 545 | datasheet ability |  | Terror from the Deep | 1 | in part | T5 K2 C3 | M166 |
| 546 | datasheet ability |  | Unstoppable Monster | 1 | in part | K3 | M166 |
| 547 | datasheet ability |  | Vicious Insight | 1 | whole | none | M166 |
| 548 | datasheet ability |  | Warp Field (Aura, Psychic) | 1 | in part | none | M166 |
| 549 | datasheet ability |  | Winged Swarm | 1 | read block missing | G4 | M166 |
| 557 | datasheet ability |  | Damaged: 1-10 wounds remaining | 1 | not measured | none | M166 |
| 558 | datasheet ability |  | Frenzied Metabolism | 1 | not measured | none | M166 |
| 559 | datasheet ability |  | Damaged: 1-10 wounds remaining | 1 | not measured | none | M166 |
| 560 | datasheet ability |  | Apex-beast | 1 | not measured | none | M166 |
| 561 | datasheet ability |  | Stalking Forward | 1 | not measured | none | M166 |
| 562 | datasheet ability |  | Hive Defences | 1 | not measured | none | M166 |
| 563 | datasheet ability |  | Seed Mucolids | 1 | not measured | L1 | M168 |

## The allied units in the Chaos Space Marines catalogue

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record |
|---:|---|---|---|---:|---|---|---|
| 1 | army rule |  | *Invulnerable Save | 1 | read block missing | G3 | M167 |
| 2 | army rule |  | Disciples of Be'lakor | 1 | in part | G6 T11 G1 W3 | M167 |
| 3 | army rule |  | Gloam Rot | 1 | in part | C9 | M167 |
| 4 | army rule |  | Greater Daemon of Khorne (Aura) | 1 | whole | X1 | none |
| 5 | army rule |  | Greater Daemon of Nurgle (Aura) | 1 | whole | X1 | none |
| 6 | army rule |  | Greater Daemon of Slaanesh (Aura) | 1 | whole | X1 | none |
| 7 | army rule |  | Greater Daemon of Tzeentch (Aura) | 1 | whole | X1 | none |
| 8 | army rule |  | Harbingers of Dread | 1 | in part | X1 | none |
| 9 | army rule |  | Huntmaster (Aura) | 1 | in part | W3 | M167 |
| 10 | army rule |  | Murderer's Cowl | 1 | whole | none | M167 |
| 11 | army rule |  | Penumbral Puppetry | 1 | whole | none | M167 |
| 12 | army rule |  | Scuttling Walker | 1 | in part | M2 | M167 |
| 13 | army rule |  | Seductive Gambit | 1 | in part | T6 G6 | M167 |
| 14 | army rule |  | Shadow's Caress | 1 | whole | S2 | M167 |
| 15 | army rule |  | The Shadow of Chaos | 1 | in part | X1 | none |
| 16 | army rule |  | Warp Rifts | 1 | not at all | X1 | none |
| 17 | datasheet ability |  | A Gory Path | 1 | not at all | M5 | M167 |
| 18 | datasheet ability |  | Altered Reality (Psychic) | 1 | in part | none | M167 |
| 19 | datasheet ability |  | Bane of Cowards | 1 | in part | M6 C2 | M167 |
| 20 | datasheet ability |  | Bastion of Corruption | 1 | not at all | R3 | M167 |
| 21 | datasheet ability |  | Beast Handler | 1 | in part | S2 | M167 |
| 22 | datasheet ability |  | Blazing Warpfire (Psychic) | 1 | whole | none | M167 |
| 23 | datasheet ability |  | Blessed by the Plague God | 1 | in part | none | M167 |
| 24 | datasheet ability |  | Blood Throne | 1 | whole | none | M167 |
| 25 | datasheet ability |  | Bloodlust | 1 | in part | T6 | M167 |
| 26 | datasheet ability |  | Bloodmaster | 1 | whole | none | M167 |
| 27 | datasheet ability |  | Bounding Leaps | 1 | whole | none | M167 |
| 28 | datasheet ability |  | Brass Stampede | 1 | in part | T6 K1 | M167 |
| 29 | datasheet ability |  | Brigand | 1 | in part | G2 | M167 |
| 30 | datasheet ability |  | Champion Slayer | 1 | in part | T2 K3 | M167 |
| 31 | datasheet ability |  | Changecaster | 1 | whole | none | M167 |
| 32 | datasheet ability |  | Close-range Killers (Aura) | 1 | whole | W3 C9 | M167 |
| 33 | datasheet ability |  | Consumed with Hunger (Aura) | 1 | whole | W3 | M167 |
| 34 | datasheet ability |  | Cutting Down the Foe | 1 | read block missing | C3 | M167 |
| 35 | datasheet ability |  | Daemon Lord of Khorne (Aura) | 1 | whole | none | M167 |
| 36 | datasheet ability |  | Daemon Lord of Nurgle (Aura) | 1 | whole | none | M167 |
| 37 | datasheet ability |  | Daemon Lord of Slaanesh (Aura) | 1 | in part | none | M167 |
| 38 | datasheet ability |  | Daemon Lord of Tzeentch (Aura) | 1 | whole | none | M167 |
| 39 | datasheet ability |  | Daemonic Locus | 1 | in part | K3 | M167 |
| 40 | datasheet ability |  | Daemonic Lord | 1 | in part | G1 C7 | M167 |
| 41 | datasheet ability |  | Damaged: 1-10 wounds remaining | 5 | whole | none | M167 |
| 42 | datasheet ability |  | Damaged: 1-13 wounds remaining | 1 | whole | none | M167 |
| 43 | datasheet ability |  | Damaged: 1-20 wounds remaining | 1 | whole | none | M167 |
| 44 | datasheet ability |  | Damaged: 1-26 wounds remaining | 1 | whole | none | M167 |
| 45 | datasheet ability |  | Damaged: 1-33 wounds remaining | 1 | whole | none | M167 |
| 46 | datasheet ability |  | Damaged: 1-5 wounds remaining | 6 | whole | none | M167 |
| 47 | datasheet ability |  | Damaged: 1-6 wounds remaining | 3 | whole | none | M167 |
| 48 | datasheet ability |  | Damaged: 1-7 wounds remaining | 5 | whole | none | M167 |
| 49 | datasheet ability |  | Damaged: 1-7 wounds remaining | 1 | in part | G5 | M167 |
| 50 | datasheet ability |  | Damaged: 1-9 wounds remaining | 7 | whole | none | M167 |
| 51 | datasheet ability |  | Dark Fervour (Aura) | 1 | in part | W3 | M167 |
| 52 | datasheet ability |  | Dazzling Acrobatics | 1 | whole | none | M167 |
| 53 | datasheet ability |  | Death’s Heads | 1 | whole | none | M167 |
| 54 | datasheet ability |  | Delightful Agonies | 1 | in part | L8 | M168 |
| 55 | datasheet ability |  | Deluge of Nurgle (Aura) | 1 | whole | W2 | M167 |
| 56 | datasheet ability |  | Devastating Charge | 1 | in part | T6 K2 | M167 |
| 57 | datasheet ability |  | Discordant Disruption (Aura) | 1 | read block missing | W2 G2 | M167 |
| 58 | datasheet ability |  | Disease of Mirth (Aura) | 1 | in part | K2 | M167 |
| 59 | datasheet ability |  | Dread Dominion (Aura) | 1 | in part | W3 | M167 |
| 60 | datasheet ability |  | Eldritch Flames (Psychic) | 1 | in part | G4 | M167 |
| 61 | datasheet ability |  | Executioner | 1 | in part | C1 T2 K2 | M167 |
| 62 | datasheet ability |  | Exploding Horrors | 1 | in part | K5 | M167 |
| 63 | datasheet ability |  | Fateskimmer | 1 | whole | none | M167 |
| 64 | datasheet ability |  | Feculent Despair (Aura, Psychic) | 1 | in part | W2 | M167 |
| 65 | datasheet ability |  | Flames of Change (Psychic) | 1 | in part | W4 D1 M1 | M167 |
| 66 | datasheet ability |  | Flank Speed | 1 | in part | M1 | M167 |
| 67 | datasheet ability |  | Fluxmaster | 1 | in part | none | M167 |
| 68 | datasheet ability |  | Font of Unreality | 1 | in part | none | M167 |
| 69 | datasheet ability |  | Formless Horror | 1 | in part | L9 | M168 |
| 70 | datasheet ability |  | Frenzied Rampage (Aura) | 1 | whole | W3 | M167 |
| 71 | datasheet ability |  | God-machine | 1 | whole | none | M167 |
| 72 | datasheet ability |  | Grav-pinned | 1 | in part | W4 D1 M1 G5 | M167 |
| 73 | datasheet ability |  | Grotesque Regeneration | 1 | not at all | K3 W3 | M167 |
| 74 | datasheet ability |  | Harbinger of Death | 1 | in part | G2 G5 | M167 |
| 75 | datasheet ability |  | Harmonic Alignment | 1 | whole | K3 | M167 |
| 76 | datasheet ability |  | Horrible Fascination (Psychic) | 1 | in part | W1 K6 G4 | M167 |
| 77 | datasheet ability |  | Horrifying Beauty  | 1 | in part | K2 C1 | M167 |
| 78 | datasheet ability |  | Horrors are Pink. Horrors are Blue. Where once there was one, now there are two. | 1 | in part | L7 | M168 |
| 79 | datasheet ability |  | Hunters from the Warp | 1 | in part | R1 | M167 |
| 80 | datasheet ability |  | Huntsman | 1 | whole | none | M167 |
| 81 | datasheet ability |  | Hysterical Frenzy | 1 | in part | T13 | M167 |
| 82 | datasheet ability |  | Infected Outbreak | 1 | in part | O1 C4 | M167 |
| 83 | datasheet ability |  | Infernal Aegis (Aura) | 1 | in part | W3 | M167 |
| 84 | datasheet ability |  | Infernal Attendants | 1 | in part | G1 C7 | M167 |
| 85 | datasheet ability |  | Jolly Gutpipes | 1 | in part | none | M167 |
| 86 | datasheet ability |  | Karnivore / No Prey Can Evade | 2 | whole | none | M167 |
| 87 | datasheet ability |  | Keep Counting! | 1 | whole | none | M167 |
| 88 | datasheet ability |  | Lord of Decapitations | 1 | whole | none | M167 |
| 89 | datasheet ability |  | Macro-extinction Protocols | 1 | in part | none | M167 |
| 90 | datasheet ability |  | Malefic Destruction | 1 | in part | G5 | M167 |
| 91 | datasheet ability |  | Malefic Impact | 1 | whole | none | M167 |
| 92 | datasheet ability |  | Manifestation of Destruction | 1 | not at all | U2 | M167 |
| 93 | datasheet ability |  | Master of Magicks (Psychic) | 1 | in part | G2 G5 | M167 |
| 94 | datasheet ability |  | Meet Your Quota! | 1 | whole | none | M167 |
| 95 | datasheet ability |  | Mesmerising Form | 1 | whole | none | M167 |
| 96 | datasheet ability |  | Methodical Destruction | 1 | in part | W4 T4 | M167 |
| 97 | datasheet ability |  | Mischief Makers (Aura) | 1 | in part | W1 | M167 |
| 98 | datasheet ability |  | Mischief and Confusion | 1 | in part | W1 K6 G4 | M167 |
| 99 | datasheet ability |  | Monarch of the Hunt | 1 | in part | W4 T4 | M167 |
| 100 | datasheet ability |  | Nurgle’s Rot (Psychic) | 1 | whole | W1 D1 | M167 |
| 101 | datasheet ability |  | Obsessive Ruthlessness | 1 | in part | none | M167 |
| 102 | datasheet ability |  | Offerings for the Dark Gods (Aura) | 1 | in part | W3 | M167 |
| 103 | datasheet ability |  | One Head Looks Back (Aura) | 1 | in part | S1 | M167 |
| 104 | datasheet ability |  | One Head Looks Forward | 1 | in part | K4 | M167 |
| 105 | datasheet ability |  | Poxbringer | 1 | in part | none | M167 |
| 106 | datasheet ability |  | Prey of the Blood God | 1 | in part | W4 T4 | M167 |
| 107 | datasheet ability |  | Preysight (Aura) | 1 | in part | W3 | M167 |
| 108 | datasheet ability |  | Prince of Darkness (Aura) | 1 | whole | none | M167 |
| 109 | datasheet ability |  | Prince of Slaanesh | 1 | in part | none | M167 |
| 110 | datasheet ability |  | Protection Protocols | 1 | in part | S2 | M167 |
| 111 | datasheet ability |  | P’tarix’s Sorcerous Syphon (Aura) | 1 | whole | W2 C9 | M167 |
| 112 | datasheet ability |  | Rage Embodied (Aura) | 1 | whole | none | M167 |
| 113 | datasheet ability |  | Relentless Carnage | 1 | in part | K1 | M167 |
| 114 | datasheet ability |  | Repair Auto-simulacra | 1 | in part | K3 | M167 |
| 115 | datasheet ability |  | Rider of the Immaterial Winds | 1 | in part | R1 | M167 |
| 116 | datasheet ability |  | Searing Flames | 1 | in part | G4 G5 | M167 |
| 117 | datasheet ability |  | Seed the Garden of Nurgle | 1 | in part | X1 | none |
| 118 | datasheet ability |  | Seething Hatred | 1 | in part | none | M167 |
| 119 | datasheet ability |  | Shadow Form | 1 | in part | X4 G4 T8 | M167 |
| 120 | datasheet ability |  | Shock Charge | 1 | in part | S2 | M167 |
| 121 | datasheet ability |  | Skullmaster’s Fury | 1 | in part | T6 G5 | M167 |
| 122 | datasheet ability |  | Skulls for Khorne | 1 | read block missing | T2 | M167 |
| 123 | datasheet ability |  | Skulls of the Fallen | 1 | in part | none | M167 |
| 124 | datasheet ability |  | Slashing Dive | 1 | in part | L3 | M168 |
| 125 | datasheet ability |  | Soporific Musk | 1 | in part | M6 C2 | M167 |
| 126 | datasheet ability |  | Split | 1 | in part | L7 | M168 |
| 127 | datasheet ability |  | Split | 1 | in part | L7 | M168 |
| 128 | datasheet ability |  | Stalker | 1 | in part | C7 | M167 |
| 129 | datasheet ability |  | Storm of Bolts | 1 | in part | W4 D1 | M167 |
| 130 | datasheet ability |  | Storm of Mutating Sorcery (Psychic) | 1 | whole | none | M167 |
| 131 | datasheet ability |  | Striding Colossus | 2 | not at all | S1 | M167 |
| 132 | datasheet ability |  | Striding Colossus | 1 | not at all | S1 | M167 |
| 133 | datasheet ability |  | Striding Colossus | 1 | not at all | S1 | M167 |
| 134 | datasheet ability |  | Sullen Malevolence (Aura) | 1 | in part | W2 C8 | M167 |
| 135 | datasheet ability |  | Swallow Energy (Psychic) | 1 | in part | G3 | M167 |
| 136 | datasheet ability |  | Symphony of Pain (Psychic) | 1 | in part | C2 | M167 |
| 137 | datasheet ability |  | Tally of Pestilence | 1 | in part | L10 | M168 |
| 138 | datasheet ability |  | Taskmaster (Aura) | 1 | whole | W3 | M167 |
| 139 | datasheet ability |  | The Dark Master (Aura) | 1 | not at all | X1 | none |
| 140 | datasheet ability |  | The Eternal Dance | 1 | in part | W1 | M167 |
| 141 | datasheet ability |  | Titanic Fire Support | 1 | read block missing | G5 | M167 |
| 142 | datasheet ability |  | Tormentbringer (Aura) | 1 | in part | none | M167 |
| 143 | datasheet ability |  | Tranceweaver | 1 | whole | none | M167 |
| 144 | datasheet ability |  | Unholy Speed | 1 | whole | none | M167 |
| 145 | datasheet ability |  | Unholy Vigour | 1 | in part | none | M167 |
| 146 | datasheet ability |  | Unrestrained Terror (Aura) | 1 | in part | W3 K2 | M167 |
| 147 | datasheet ability |  | Virulent Blessing (Psychic) | 1 | in part | none | M167 |
| 148 | datasheet ability |  | Vortex Terrors (Psychic) | 1 | whole | none | M167 |
| 149 | datasheet ability |  | Warp Storms (Psychic) | 1 | in part | K2 | M167 |
| 150 | datasheet ability |  | Wrath of the Omnissiah | 1 | whole | none | M167 |
