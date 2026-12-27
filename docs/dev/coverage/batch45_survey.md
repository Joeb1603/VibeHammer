# Batch 4.5 survey: Astra Militarum (M200, D-230)

Every rule text not applied in the Astra Militarum catalogue at M200 (its own datasheets' and the allied units' it offers: every allied text it offers is applied, by batch 4.3), the abilities of its 31 datasheets that don't load yet (case X7: hulls without a sourced footprint), BSData's "Orders" and "Hero of Hades Hive" profiles the fetch tool skips (X9) and the abilities on non-weapon wargear, not selectable today (X10), read by hand. **Cases** are the new block cases the rule needs (legend below; none: today's blocks express it, only its record is left). **Record** is the milestone that writes its record (M200: the Crucible's, written with this survey; M201: data, no record of a rule). **Keys** is how many source keys share the text (for X7, X9 and X10: the datasheets that carry it). **Reader** is the sentence-form reader's verdict (D-157, `--as-of m169`), for comparison. The same rows, with each text's hash, are `batch45_survey.json`; `D230_Survey` checks that every rule not applied in the catalogue has a row. Written once by M200, not regenerated: each record milestone applies its rows.

## Totals

| Record | Rules | Keys | Need no new case |
|---|---:|---:|---:|
| M200 | 3 | 3 | 3 |
| M201 | 10 | 28 | 10 |
| M205 | 60 | 60 | 60 |
| M206 | 50 | 51 | 50 |
| M207 | 48 | 54 | 2 |
| M208 | 33 | 33 | 0 |
| M209 | 50 | 78 | 34 |
| M210 | 7 | 7 | 0 |
| all | 261 | 314 | 159 |

"Need no new case": no case of M202, M203, M204 or M210 (an X case is no engine work). Texts needing a case of each engine milestone (a text can need several): M202 48, M203 30, M204 20; the long tail (M210) 7.

## The cases

| Case | Built in | Kind | What | Rules |
|---|---|---|---|---:|
| OR1 | M202 | orders | Orders as data: an Order's definition (the six of Voice of Command, and the extra Orders a detachment rule or enhancement adds: On My Signal, Target Weak Spot, Move to the Shadows); an Order affecting a unit until its player's next Command phase, one at a time (a later one replaces it), ending when the unit becomes Battle-shocked; only ASTRA MILITARUM models gain its benefit; the condition "affected by an Order" or "by the X Order" | 9 |
| OR2 | M202 | orders | issuing: an OFFICER model's allowance (its datasheet's Orders line: N Orders a battle round, to units of keywords, only some Orders), issued in its player's Command phase and at the end of a phase in which it disembarked or was set up, to one eligible friendly unit within 6" of it that is not Battle-shocked; its player's decision (the Order and the unit) | 13 |
| OR3 | M202 | orders | changes to issuing: the range (12", 24", from a token, from the TRANSPORT the OFFICER is embarked in, regardless of range), the units eligible (more keywords, any ASTRA MILITARUM unit, some Orders only), the count (+1, once per battle, not counted), the moments (the start of any phase, the opponent's Command phase, a unit disembarking nearby, an enemy unit set up within 8"), and several units per issue (up to N others within N", every other eligible unit within 6", any number) | 22 |
| OR4 | M202 | orders | an Order's lasting: two different Orders at a time, until a new Order, Battle-shock or the battle's end, not ending on Battle-shock, an Order that comes with every Order issued to the unit, an Order the unit selects for itself, Orders shared by two units for a phase | 7 |
| CV1 | M203 | cover | the benefit of cover (or an invulnerable save) for a model not fully visible to every model in the attacking unit because of named models: this model, a friendly VEHICLE, a FORTIFICATION, a SMOKE unit's models (15.10's query and D-198's hand-written Selfless Protector, generalised) | 5 |
| CN4 | M203 | condition | unit-state conditions: was charged this turn; disembarked from this TRANSPORT this turn; a model with a W characteristic of N or more (a keyword grant's exclusion); wholly within N" of friendly units of a filter, or of a battlefield edge; your WARLORD is a model of keywords; targeted with a named stratagem this phase | 7 |
| AT3 | M203 | attack | attack filters: the target within half range of the weapon, or always counted within half range (against MONSTER or VEHICLE units); the target model has the benefit of cover against the attack; units hit by weapons of an ability, a test's modifier for units hit by a named weapon | 4 |
| ST3 | M203 | stratagem | a TARGET of two units, one of each of two filters, within N" of and visible to each other; a unit that can be targeted with Stratagems while Battle-shocked; "it can only target that enemy unit" when its models fight; a rule's shooting at a unit the rule selected (not the trigger's), and with one model's named weapons only | 7 |
| MD1 | M203 | modifier | a modifier that replaces Battle-shock's OC 0 ("subtract 1 from the OC ... instead of changing it to 0"): the modifier pipeline's `instead_of` (D-147) in a record | 1 |
| GR1 | M203 | grant | a rule (a record) granted by another rule to units of a filter: a detachment rule giving units the Signal Flares ability, an enhancement giving its bearer Voice of Command and the OFFICER keyword | 2 |
| CN5 | M203 | condition | whom a rule reaches: a redeploy of up to N other units (the rule's own unit excluded) while the bearer itself is on the battlefield (not embarked: Guerrilla Honours); an enhancement's trigger on an enemy unit of keywords ending a Normal, Advance, Charge or Fall Back move in any phase within N" of the bearer's unit (measured from the whole unit: Tripwires) | 2 |
| AT4 | M203 | attack | a modifier to every attack of an enemy model whose closest eligible target is the rule's unit, whatever the attack targets (COURAGEOUS DIVERSION, the text's literal reading); close quarters for every ranged weapon of a unit (Ceaseless Cannonade: enemy units within Engagement Range as targets provided no other friendly unit is engaged with them, [BLAST] included, and no Hit roll penalty for being engaged except for [INDIRECT FIRE] attacks; M168b's `close_quarters` names its weapons) | 2 |
| MU1 | M203 | muster | a muster selection of one or more units with no cap (the Steel Hammer's Keywords: ASTRA MILITARUM TITANIC units gaining CHARACTER; D-174's muster "select" needs an "up_to") | 1 |
| SD1 | M204 | death | shoot on death: a destroyed model not removed until it has shot after the attacking unit's attacks (on a roll; then removed, its Deadly Demise then), the shooting twin of app 05.04.05; and a model set back up with D3 wounds | 3 |
| DD1 | M204 | death | 24.08 Deadly Demise changed: it triggers on 3+ or 4+ instead of 6 (its own, or a model a named weapon destroyed), or a rule's own roll replaces it | 3 |
| FD1 | M204 | transport | transport counts: a model taking 2 spaces counted as 2 models for 24.14 Firing Deck; +1 OC for every 3 models embarked; a non-INFANTRY model embarking as INFANTRY and taking N spaces | 4 |
| AR1 | M204 | roll | rolls for units: a roll for each unit of a filter with at most N successes by battle size (Incursion 2, Strike Force 3, Onslaught 4); a pool of one D6 per model of the unit suffering it; rolls for the target and every unit within 3" of it, their mortal wounds once the model has finished its attacks | 3 |
| EM1 | M204 | transport | transports beyond D-189: a rule's embark of its unit or TARGET, unengaged, every model within 3" of a TRANSPORT of a filter (18.02's distance; D-189's step takes "wholly within N"" of the rule's own TRANSPORT) at the end of a phase or a turn, or before a charge move (the charging unit then selects new targets: HASTY EXTRACTION); a passenger's own permission to disembark after its TRANSPORT Advanced (it counts as having made a Normal move and cannot charge: Vanguard Honours; D-189's permissions are the TRANSPORT's); an objective kept while the bearer's unit or the TRANSPORT it is embarked within is in range (Bold Leadership: D-187's secure step from the TRANSPORT); a disembark of one or more units embarked within the rule's TRANSPORT (Airborne Insertion, at the end of the opponent's Movement phase: D-189's step disembarks the rule's own unit; M206, D-236) | 6 |
| RS1 | M204 | reserves | a set-up from Reserves wholly within N" of a battlefield edge (instead of 20.03's 6") and more than N" from every enemy unit | 1 |
| LA1 | M210 | long tail | Loyal Protector: a model joining a COMMAND SQUAD unit at the start of the Declare Battle Formations step (its Starting Strength increased, 3 transport spaces, never the Warlord, no Enhancements; destroyed if it cannot join) | 2 |
| LA2 | M210 | long tail | Unit Composition: up to two Leader units attached to one bodyguard unit (at most one COMMAND SQUAD), made separate units with their original Starting Strengths when the bodyguard unit is destroyed (19.01, 19.02) | 1 |
| LA3 | M210 | long tail | Callous Sacrifice: enemy units not engaged for selecting targets of the unit's ranged weapons, and a D6 each time an enemy model loses a wound while engaged with it (one model of the unit destroyed on 4+ once the attacks are resolved) | 1 |
| LA4 | M210 | long tail | the Deathstrike: its Deathstrike Target marker designated or moved, and the Plasma Warhead weapon ability (a datasheet's own weapon ability, refused today: its attacks against every unit within 6" of the marker, only if the model Remained Stationary) | 1 |
| LA5 | M210 | long tail | the Aegis Defence Line: a fortification set up as connected sections (no footprint form), with models set up or moving on its platform (13.06's upper surfaces); out with the z axis (D-119) if M210 finds no 2D reading (D-230 ruling 3) | 2 |
| X2 | faction | out | Crucible: a "not_in_play": {"crucible": true} record (D-178), written by M200 (M201 for the texts it brings into the files) | 12 |
| X3 | faction | inventory | already played: a core rule's restatement (10.05 Assault, 24.33 Stealth), a Warlord rule the catalogue's "warlord" carries, a detachment tag the catalogue's "tags" carry, a transport capacity M111's block reads; the record milestone marks it applied by an inert hand-written record | 6 |
| X5 | M201 | data | a link the fetch tool keeps that BSData hides or the app drops: the Primaris Psyker's bare Feel No Pain (refuses its datasheet at build), the COMMAND SQUADs' Feel No Pain 4+ (BSData shows it only while a Loyal Protector has joined) | 1 |
| X7 | M201 | load | the datasheet doesn't load yet (a hull without a sourced footprint, 17.02): read from its file, its hash the text's, the reader not run; M201 makes it load where a footprint is sourced | 41 |
| X9 | M201 | data | a BSData profile type the fetch tool skips ("Orders", "Hero of Hades Hive"): M201 reads every faction's skipped profile types into the datasheet files (PF1, D-230 ruling 4), so the text gets an inventory key; its hash BSData's text's, the reader not run | 17 |
| X10 | M201 | data | an ability on non-weapon wargear (a vox-caster, a medi-pack, a standard, a shield): not selectable today (D-179 section 2, D-200 section 4: no inventory key); M181d builds its key (WG1, D-230 ruling 4) and M201 takes it for Astra Militarum; its hash the text's, the reader not run | 23 |


## The rules inventory (not applied at M200)

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record | Note |
|---:|---|---|---|---:|---|---|---|---|
| 1 | army rule |  | Assault | 1 | not at all | X3 | M206 | restates 10.05 assault shooting: inert core_definition |
| 2 | army rule |  | Embarking | 1 | not at all | FD1 | M208 | 2 spaces per model (M174b's transport spaces) and Firing Deck's count |
| 3 | army rule |  | Ogryn Bodyguard | 1 | not at all | none | M206 | the OFFICER models of its unit have Feel No Pain 4+ (an effect's models) |
| 4 | army rule |  | Signal Flares | 2 | in part | none | M206 | also the Designation Force's detachment rule of the same text (2 keys): a selection in the Shooting phase, +3" detection range (D-168) |
| 5 | army rule |  | Unit Composition | 1 | in part | LA2 | M210 |  |
| 6 | army rule |  | Voice Of Command | 1 | in part | OR1 OR2 | M207 | the army rule: the six Orders and the issuing |
| 7 | datasheet ability |  | Airborne Insertion | 1 | in part | EM1 | M208 | the disembark of units embarked within the rule's TRANSPORT at the end of the opponent's Movement phase (D-189's step disembarks the rule's own unit; moved from M206, D-236) |
| 8 | datasheet ability |  | Aquiline Prow | 1 | in part | none | M206 |  |
| 9 | datasheet ability |  | Bring it Down! | 1 | whole | none | M206 |  |
| 10 | datasheet ability |  | Brutal Disciplinarian | 1 | in part | none | M206 | two texts (Commissar Graves 24" and visible; on foot 12"): destroy_model and end_battle_shock (D-174, D-165) |
| 11 | datasheet ability |  | Brutal Disciplinarian | 1 | in part | none | M206 | two texts (Commissar Graves 24" and visible; on foot 12"): destroy_model and end_battle_shock (D-174, D-165) |
| 12 | datasheet ability |  | Cadia Stands! | 1 | in part | none | M206 |  |
| 13 | datasheet ability |  | Covering Fire | 1 | in part | none | M206 | overwatch hits_on 5+, 4+ near a PLATOON unit (D-167) |
| 14 | datasheet ability |  | Covert Stealth Team | 1 | in part | none | M206 | needs M181b's forced ingress move (ArrivalRules::must) merged |
| 15 | datasheet ability |  | Damaged: 1-5 Wounds Remaining | 1 | whole | none | M206 | two texts (Valkyrie, Avenger Strike Fighter) |
| 16 | datasheet ability |  | Damaged: 1-5 Wounds Remaining | 1 | whole | none | M206 | two texts (Valkyrie, Avenger Strike Fighter) |
| 17 | datasheet ability |  | Daring Recon | 1 | whole | none | M206 |  |
| 18 | datasheet ability |  | Embarking | 1 | not at all | FD1 | M208 | the Krieg Heavy Weapons Squad's |
| 19 | datasheet ability |  | Enginseer | 1 | in part | none | M206 |  |
| 20 | datasheet ability |  | Fiery Vengeance | 1 | in part | ST3 | M208 | shooting at the destroyer of a friendly unit (a selected unit) |
| 21 | datasheet ability |  | Final Duty | 1 | in part | SD1 | M208 |  |
| 22 | datasheet ability |  | Get Back in the Fight | 1 | whole | none | M206 | the Cadian Castellan's (the Front-line Commander [Crucible]'s text is X2) |
| 23 | datasheet ability |  | Get Back in the Fight | 1 | whole | X2 | M200 | Front-line Commander [Crucible] |
| 24 | datasheet ability |  | Grenadiers | 1 | in part | none | M206 | "the Grenade Stratagem" read as 15.05 Explosives (own decision), 0CP once per turn |
| 25 | datasheet ability |  | Grim Demeanour | 1 | whole | none | M206 |  |
| 26 | datasheet ability |  | Grim Determination | 1 | in part | OR4 ST3 | M207 |  |
| 27 | datasheet ability |  | Gung-ho Command | 1 | whole | none | M206 |  |
| 28 | datasheet ability |  | Hero of Hades Hive | 1 | in part | X9 | M207 | a choice each Command phase of BSData's three "Hero of Hades Hive" abilities (rows of their own) |
| 29 | datasheet ability |  | Holy Piety | 1 | in part | none | M206 |  |
| 30 | datasheet ability |  | Horsemasters | 1 | whole | none | M206 |  |
| 31 | datasheet ability |  | Icon of Discipline | 1 | whole | none | M206 |  |
| 32 | datasheet ability |  | Independent Operatives | 1 | not at all | OR4 | M207 |  |
| 33 | datasheet ability |  | Jungle Fighters | 1 | in part | CN4 | M208 | "was charged this turn" |
| 34 | datasheet ability |  | Leading the Charge | 1 | in part | none | M206 |  |
| 35 | datasheet ability |  | Like Fighting a Shadow | 1 | in part | none | M206 |  |
| 36 | datasheet ability |  | Lord Castellan | 1 | in part | OR4 | M207 |  |
| 37 | datasheet ability |  | Loyal Protector | 1 | in part | LA1 | M210 | two texts (Nork Deddog, Ogryn Bodyguard) |
| 38 | datasheet ability |  | Loyal Protector | 1 | in part | LA1 | M210 | two texts (Nork Deddog, Ogryn Bodyguard) |
| 39 | datasheet ability |  | Malign Wardings (Psychic) | 1 | in part | none | M206 | Feel No Pain 4+ against Psychic Attacks while leading (D-174) |
| 40 | datasheet ability |  | Mechanised Spearhead | 1 | in part | OR3 | M207 |  |
| 41 | datasheet ability |  | Mobile Firebase | 1 | whole | X2 | M200 | Sentinel Commander [Crucible] |
| 42 | datasheet ability |  | Mobile Hunter-killers | 1 | whole | none | M206 |  |
| 43 | datasheet ability |  | Omnissiah’s Blessing | 1 | in part | none | M206 |  |
| 44 | datasheet ability |  | One-man Army | 1 | in part | none | M206 | an enemy has_shot of targets near the model, then shooting at the trigger (D-175) |
| 45 | datasheet ability |  | Point-blank Barrage | 1 | in part | none | M206 |  |
| 46 | datasheet ability |  | Political Overwatch | 1 | in part | none | M206 |  |
| 47 | datasheet ability |  | Precision Drop | 1 | in part | none | M206 |  |
| 48 | datasheet ability |  | Psychic Barrier (Psychic) | 1 | in part | none | M206 |  |
| 49 | datasheet ability |  | Rearm, Reload, Fire | 1 | whole | OR1 | M207 |  |
| 50 | datasheet ability |  | Remorseless Barrage | 1 | in part | AT3 | M208 | units hit by [INDIRECT FIRE] weapons; -1 for INFANTRY hit by the multiple rocket launcher |
| 51 | datasheet ability |  | Screening Line | 1 | whole | none | M206 |  |
| 52 | datasheet ability |  | Senior Officer | 1 | whole | none | M206 |  |
| 53 | datasheet ability |  | Servo-sentry | 1 | in part | ST3 | M208 | one model's named weapons |
| 54 | datasheet ability |  | Shock Troops | 1 | in part | none | M206 | 14.03's secure step (D-167) |
| 55 | datasheet ability |  | Shoot Sharp and Scarper | 1 | in part | none | M206 |  |
| 56 | datasheet ability |  | Storm Troopers | 1 | whole | none | M206 |  |
| 57 | datasheet ability |  | Summary Execution | 1 | in part | none | M206 |  |
| 58 | datasheet ability |  | Supreme Commander | 1 | not at all | X3 | M206 | the catalogue's Warlord rule "must" (inert warlord_listed) |
| 59 | datasheet ability |  | Tactical Genius | 1 | in part | none | M206 |  |
| 60 | datasheet ability |  | Tanith Camo-cloaks | 1 | whole | none | M206 |  |
| 61 | datasheet ability |  | Tempestor Prime | 1 | whole | none | M206 |  |
| 62 | datasheet ability |  | The Collegiate Astrolex | 1 | whole | none | M206 |  |
| 63 | datasheet ability |  | The Lord Solar | 1 | whole | none | M206 |  |
| 64 | datasheet ability |  | Thunderous Head-butt | 1 | in part | none | M206 |  |
| 65 | datasheet ability |  | Tough to Kill | 1 | in part | SD1 | M208 | set back up with D3 wounds |
| 66 | datasheet ability |  | Using Commissar Graves | 1 | whole | none | M206 | a muster cap over two datasheets (D-196's "at_most") |
| 67 | datasheet ability |  | Vengeance for the Omnissiah | 1 | in part | none | M206 |  |
| 68 | datasheet ability |  | Wall of Muscle | 1 | whole | none | M206 |  |
| 69 | datasheet ability |  | War Hymns | 1 | whole | none | M206 |  |
| 70 | datasheet ability |  | Warrior Elite | 1 | in part | OR4 | M207 |  |
| 71 | datasheet ability |  | Will of Iron | 1 | in part | none | M206 |  |
| 72 | datasheet ability |  | You 'Eard 'Em | 1 | not at all | X2 | M200 | Augmented Bone 'Ead [Crucible] |
| 73 | wargear ability |  | Feel No Pain 4+ | 5 | in part | X5 | M201 | the Primaris Psyker's bare core link (Malign Wardings' definition) and the four COMMAND SQUADs' Feel No Pain 4+ (Ogryn Bodyguard's, hidden in BSData until a Loyal Protector joins) |
| 74 | detachment rule | Abhuman Auxiliaries | Absolutist Principles | 1 | in part | OR3 X3 | M207 | the ABHUMAN tag is the catalogue's |
| 75 | detachment rule | Armoured Infantry | Keywords | 1 | not at all | CN4 | M208 | excluding units with a model of W 13 or more |
| 76 | detachment rule | Armoured Infantry | Squadron Command | 1 | not at all | OR1 OR3 | M207 | with the On My Signal Order |
| 77 | detachment rule | Bridgehead Strike | Fire Zone Purge | 1 | in part | CN4 | M208 | if your WARLORD is a MILITARUM TEMPESTUS OFFICER |
| 78 | detachment rule | Combined Arms | Born Soldiers | 1 | in part | none | M205 |  |
| 79 | detachment rule | Designation Force | Designated Targets | 1 | not at all | GR1 X3 | M208 | gives Signal Flares; the RECON tag is the catalogue's |
| 80 | detachment rule | Grizzled Company | Ruthless Discipline | 1 | in part | OR1 OR3 | M207 |  |
| 81 | detachment rule | Hammer of the Emperor | Iron Tread | 1 | in part | none | M205 | advance instead +6" and move_through enemy models (D-166) |
| 82 | detachment rule | Mechanised Assault | Armoured Fist | 1 | in part | none | M205 |  |
| 83 | detachment rule | Recon Element | Masters of Camouflage | 1 | not at all | none | M205 |  |
| 84 | detachment rule | Siege Regiment | Artillery Support | 1 | in part | AR1 | M208 |  |
| 85 | detachment rule | Siege Regiment | Stealth | 1 | in part | X3 | M205 | restates 24.33 (inert core_definition) |
| 86 | detachment rule | Steel Hammer | Ceaseless Cannonade | 1 | in part | AT4 | M208 | close quarters for every ranged weapon, [INDIRECT FIRE] attacks keeping the penalty (M205's draft, D-235) |
| 87 | detachment rule | Steel Hammer | Keywords | 1 | in part | MU1 | M208 | a muster selection gaining CHARACTER, with no cap (M205's draft, D-235) |
| 88 | enhancement | Abhuman Auxiliaries | Exemplar of Duty | 1 | in part | none | M205 |  |
| 89 | enhancement | Abhuman Auxiliaries | Sharp Eyes, Light Fingers | 1 | in part | none | M205 | Dead-shot's form (D-198) |
| 90 | enhancement | Armoured Infantry | Exemplary Officer | 1 | in part | OR3 | M207 |  |
| 91 | enhancement | Armoured Infantry | Grand Strategist | 1 | in part | none | M205 | a redeploy of up to two units into Strategic Reserves (D-152, D-187) |
| 92 | enhancement | Armoured Infantry | Master Manoeuvrist | 1 | in part | EM1 | M208 | an embark within 3" of an ASTRA MILITARUM TRANSPORT (M205's draft, D-235) |
| 93 | enhancement | Armoured Infantry | Omnissian Unguents (Aura) | 1 | in part | none | M205 |  |
| 94 | enhancement | Bridgehead Strike | Bombast-class Vox-array | 1 | not at all | OR3 | M207 | if the unit has the Master Vox wargear ability (X10) |
| 95 | enhancement | Bridgehead Strike | Priority-drop Beacon | 1 | not at all | none | M205 |  |
| 96 | enhancement | Combined Arms | Death Mask of Ollanius | 1 | in part | MD1 | M208 |  |
| 97 | enhancement | Combined Arms | Drill Commander | 1 | in part | none | M205 |  |
| 98 | enhancement | Combined Arms | Grand Strategist | 1 | in part | OR3 | M207 | one additional Order |
| 99 | enhancement | Combined Arms | Reactive Command | 1 | in part | OR3 | M207 |  |
| 100 | enhancement | Designation Force | Long-range Scout | 1 | in part | none | M205 |  |
| 101 | enhancement | Designation Force | Recon Star | 1 | not at all | none | M205 |  |
| 102 | enhancement | Grizzled Company | Abhuman Detail | 1 | in part | OR3 | M207 | and the bodyguard list widened (D-189) |
| 103 | enhancement | Grizzled Company | Aquilan Eye | 1 | in part | OR1 | M207 | the Target Weak Spot Order |
| 104 | enhancement | Grizzled Company | Laud Hailer | 1 | not at all | OR3 | M207 |  |
| 105 | enhancement | Grizzled Company | Spec Ops Veteran | 1 | in part | OR1 | M207 | the Move to the Shadows Order |
| 106 | enhancement | Hammer of the Emperor | Calm Under Fire | 1 | in part | OR3 | M207 |  |
| 107 | enhancement | Hammer of the Emperor | Indomitable Steed | 1 | in part | none | M205 |  |
| 108 | enhancement | Hammer of the Emperor | Regimental Banner | 1 | not at all | none | M205 |  |
| 109 | enhancement | Hammer of the Emperor | Veteran Crew | 1 | whole | none | M205 |  |
| 110 | enhancement | Mechanised Assault | Bold Leadership | 1 | in part | EM1 | M208 | 14.03's secure step from the TRANSPORT the bearer is embarked within (M205's draft, D-235) |
| 111 | enhancement | Mechanised Assault | Sacred Unguents | 1 | in part | none | M205 |  |
| 112 | enhancement | Mechanised Assault | Smoke Grenades | 1 | in part | CN4 | M208 | wholly within 3" of friendly TRANSPORT models |
| 113 | enhancement | Mechanised Assault | Vanguard Honours | 1 | in part | EM1 | M208 | the passenger's disembark after its TRANSPORT Advanced (M205's draft, D-235) |
| 114 | enhancement | Recon Element | Guerrilla Honours | 1 | whole | CN5 | M208 | a redeploy of three other units, the bearer on the battlefield (M205's draft, D-235) |
| 115 | enhancement | Recon Element | Scare Gas Grenades | 1 | in part | none | M205 |  |
| 116 | enhancement | Recon Element | Survival Gear | 1 | in part | none | M205 |  |
| 117 | enhancement | Recon Element | Tripwires | 1 | in part | CN5 | M208 | a trigger on enemy moves of any phase near the bearer's unit (M205's draft, D-235) |
| 118 | enhancement | Siege Regiment | Eager Advance | 1 | in part | none | M205 |  |
| 119 | enhancement | Siege Regiment | Flash Grenades | 1 | whole | none | M205 |  |
| 120 | enhancement | Siege Regiment | Legacy Sidearm | 1 | in part | none | M205 |  |
| 121 | enhancement | Siege Regiment | Stalwart's Honours | 1 | not at all | OR4 | M207 |  |
| 122 | enhancement | Steel Hammer | Assault Hatches | 1 | not at all | none | M205 |  |
| 123 | enhancement | Steel Hammer | Battalion Commander | 1 | whole | GR1 OR2 | M207 |  |
| 124 | enhancement | Steel Hammer | Engine Speaker | 1 | in part | none | M206 | a rider on Omnissiah's Blessing (D-167): with that record, so M206's |
| 125 | enhancement | Steel Hammer | Titan Killer | 1 | whole | none | M205 |  |
| 126 | stratagem | Abhuman Auxiliaries | LOW PROFILE | 1 | in part | none | M205 |  |
| 127 | stratagem | Abhuman Auxiliaries | STIRRED TO ACTION | 1 | in part | none | M205 |  |
| 128 | stratagem | Abhuman Auxiliaries | THICK-SKULLED OBDURANCE | 1 | in part | none | M205 |  |
| 129 | stratagem | Armoured Infantry | BURST OF SPEED | 1 | in part | none | M205 |  |
| 130 | stratagem | Armoured Infantry | COMBINED FIRE | 1 | whole | none | M205 |  |
| 131 | stratagem | Armoured Infantry | MOBILE FIREBASE | 1 | in part | none | M205 |  |
| 132 | stratagem | Armoured Infantry | OPENING SALVO | 1 | in part | none | M205 |  |
| 133 | stratagem | Armoured Infantry | ORDER THE ADVANCE | 1 | in part | none | M205 |  |
| 134 | stratagem | Armoured Infantry | SUPPORTING ORDNANCE | 1 | whole | none | M205 |  |
| 135 | stratagem | Bridgehead Strike | FIRING HOT | 1 | in part | none | M205 |  |
| 136 | stratagem | Bridgehead Strike | ON MY POSITION | 1 | whole | none | M205 |  |
| 137 | stratagem | Bridgehead Strike | SERVO‑DESIGNATORS | 1 | in part | none | M205 |  |
| 138 | stratagem | Combined Arms | COORDINATED ACTION | 1 | in part | OR4 ST3 | M207 |  |
| 139 | stratagem | Combined Arms | FIELDS OF FIRE | 1 | in part | ST3 | M208 |  |
| 140 | stratagem | Combined Arms | FLEXIBLE COMMAND | 1 | in part | OR3 | M207 |  |
| 141 | stratagem | Combined Arms | INSPIRED COMMAND | 1 | in part | OR3 | M207 |  |
| 142 | stratagem | Combined Arms | REINFORCEMENTS! | 1 | in part | none | M205 | place_unit's copy in Strategic Reserves (D-175) |
| 143 | stratagem | Combined Arms | STALWART PROTECTOR | 1 | in part | CV1 | M208 |  |
| 144 | stratagem | Designation Force | CLOSE-RANGE DETECTION | 1 | in part | none | M205 |  |
| 145 | stratagem | Designation Force | SUMP-SMOG SCREEN | 1 | in part | CV1 | M208 |  |
| 146 | stratagem | Designation Force | TRIGGERED ALERTS | 1 | in part | none | M205 |  |
| 147 | stratagem | Grizzled Company | ADDITIONAL ARMOUR | 1 | whole | none | M205 |  |
| 148 | stratagem | Grizzled Company | MORDIAN MINUTE | 1 | in part | OR1 | M207 |  |
| 149 | stratagem | Grizzled Company | NO RETREAT! | 1 | in part | OR1 | M207 |  |
| 150 | stratagem | Grizzled Company | PURGING FIRE | 1 | in part | OR1 | M207 |  |
| 151 | stratagem | Grizzled Company | SNAP TO IT | 1 | in part | OR3 | M207 |  |
| 152 | stratagem | Grizzled Company | VETERAN SHARPSHOOTERS | 1 | whole | none | M205 |  |
| 153 | stratagem | Hammer of the Emperor | ABLATIVE PLATING | 1 | in part | none | M205 |  |
| 154 | stratagem | Hammer of the Emperor | BLAZING ADVANCE | 1 | whole | none | M205 |  |
| 155 | stratagem | Hammer of the Emperor | CRASH THROUGH | 1 | in part | none | M205 |  |
| 156 | stratagem | Hammer of the Emperor | FINAL HOUR | 1 | in part | none | M205 |  |
| 157 | stratagem | Hammer of the Emperor | FURIOUS CANNONADE | 1 | in part | none | M205 |  |
| 158 | stratagem | Hammer of the Emperor | TACTICAL WITHDRAWAL | 1 | whole | none | M205 |  |
| 159 | stratagem | Mechanised Assault | CLEAR AND SECURE | 1 | in part | none | M205 |  |
| 160 | stratagem | Mechanised Assault | HASTY EXTRACTION | 1 | in part | EM1 | M208 | a charge target's embark within 3" of a TRANSPORT, the charger re-selecting (M205's draft, D-235) |
| 161 | stratagem | Mechanised Assault | MOVE OUT | 1 | in part | EM1 | M208 | an embark within 3" of a TRANSPORT (M205's draft, D-235) |
| 162 | stratagem | Mechanised Assault | RAPID DISPERSAL | 1 | in part | none | M205 |  |
| 163 | stratagem | Mechanised Assault | SWIFT INTERCEPTION | 1 | in part | none | M205 |  |
| 164 | stratagem | Mechanised Assault | VOX-RELAY | 1 | in part | OR3 | M207 |  |
| 165 | stratagem | Recon Element | COURAGEOUS DIVERSION | 1 | in part | AT4 | M208 | -1 to hit for an enemy model whose closest eligible target is the unit (M205's draft, D-235) |
| 166 | stratagem | Recon Element | CRACK SHOTS | 1 | whole | none | M205 |  |
| 167 | stratagem | Recon Element | DRAW THEM OUT | 1 | whole | none | M205 |  |
| 168 | stratagem | Recon Element | SCOUTING OUTRIDERS | 1 | in part | CN4 | M208 | wholly within 10" of a battlefield edge |
| 169 | stratagem | Recon Element | SCRAMBLE FIELD | 1 | in part | none | M205 |  |
| 170 | stratagem | Recon Element | TANGLEFOOT GRENADES | 1 | in part | none | M205 |  |
| 171 | stratagem | Siege Regiment | CALLOUS SACRIFICE | 1 | in part | LA3 | M210 |  |
| 172 | stratagem | Siege Regiment | FLARE BURST | 1 | in part | none | M205 |  |
| 173 | stratagem | Siege Regiment | FURIOUS FUSILLADE | 1 | in part | AT3 | M208 | within half range |
| 174 | stratagem | Siege Regiment | MINEFIELD | 1 | in part | AR1 | M208 | one D6 per model of the enemy unit, at most 6 mortal wounds |
| 175 | stratagem | Siege Regiment | OVER THE TOP | 1 | in part | OR3 | M207 |  |
| 176 | stratagem | Siege Regiment | TRENCH FIGHTERS | 1 | in part | none | M205 |  |
| 177 | stratagem | Steel Hammer | ACCURACY UNDER PRESSURE | 1 | whole | none | M205 |  |
| 178 | stratagem | Steel Hammer | ADAMANTINE BEHEMOTH | 1 | in part | none | M205 |  |
| 179 | stratagem | Steel Hammer | ENGINE OF WRATH | 1 | in part | ST3 | M208 |  |
| 180 | stratagem | Steel Hammer | IMPOSING ARRIVAL | 1 | not at all | RS1 | M208 |  |
| 181 | stratagem | Steel Hammer | SHATTERING SALVO | 1 | whole | none | M205 |  |
| 182 | stratagem | Steel Hammer | WITHERING FIREPOWER | 1 | whole | none | M205 |  |

## The datasheets that don't load (X7)

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record | Note |
|---:|---|---|---|---:|---|---|---|---|
| 183 | datasheet ability |  | Ablative Plating | 1 | not measured | X7 | M209 | Rogal Dorn Battle Tank |
| 184 | datasheet ability |  | Armour Obliteration | 1 | not measured | X7 DD1 | M209 | Banesword |
| 185 | datasheet ability |  | Armoured Spearhead | 1 | not measured | X7 | M209 | Leman Russ Battle Tank |
| 186 | datasheet ability |  | Banehammer | 1 | not measured | X7 X3 | M209 | a transport capacity written as an ability named for its datasheet: M201 checks the transport block |
| 187 | datasheet ability |  | Called Shots | 1 | not measured | X7 | M209 | Rogal Dorn Commander |
| 188 | datasheet ability |  | Close-quarters Warfare | 1 | not measured | X7 | M209 | close_quarters' no_hit_penalty (D-175) |
| 189 | datasheet ability |  | Close-range Titan Killer | 1 | not measured | X7 AT3 | M209 | Doomhammer |
| 190 | datasheet ability |  | Compact | 1 | not measured | X7 FD1 | M209 | Cyclops Demolition Vehicle |
| 191 | datasheet ability |  | Concussive Wave | 1 | not measured | X7 AR1 | M209 | Stormsword |
| 192 | datasheet ability |  | Convoy Escort Vehicle | 1 | not measured | X7 | M209 | Hippogriff AFV |
| 193 | datasheet ability |  | Damaged: 1-4 Wounds Remaining | 13 | not measured | X7 | M209 | 13 hull datasheets (a record of the same text in another catalogue) |
| 194 | datasheet ability |  | Damaged: 1-6 Wounds Remaining | 2 | not measured | X7 | M209 | Rogal Dorn Battle Tank and Commander (a record of the same text in another catalogue) |
| 195 | datasheet ability |  | Damaged: 1-8 Wounds Remaining | 8 | not measured | X7 | M209 | 8 Baneblade-hull datasheets |
| 196 | datasheet ability |  | Death Befitting An Officer | 1 | not measured | X7 SD1 | M209 | Leman Russ Commander |
| 197 | datasheet ability |  | Deathstrike Missile | 1 | not measured | X7 LA4 | M210 | Deathstrike |
| 198 | datasheet ability |  | Defence Line | 1 | not measured | X7 CV1 | M209 | Aegis Defence Line (waits for LA5's footprint) |
| 199 | datasheet ability |  | Demolition Charges | 1 | not measured | X7 DD1 | M209 | Cyclops Demolition Vehicle |
| 200 | datasheet ability |  | Deployment | 1 | not measured | X7 LA5 | M210 | Aegis Defence Line |
| 201 | datasheet ability |  | Earthshaker Rounds | 1 | not measured | X7 | M209 | Basilisk |
| 202 | datasheet ability |  | Emplacement Platform | 1 | not measured | X7 LA5 | M210 | Aegis Defence Line |
| 203 | datasheet ability |  | Flak Battery | 1 | not measured | X7 | M209 | Hydra |
| 204 | datasheet ability |  | Flush Them Out | 1 | not measured | X7 | M209 | Hellhound |
| 205 | datasheet ability |  | Furious Barrage | 1 | not measured | X7 | M209 | OC -1 with a bound of 1 (02.02.01) |
| 206 | datasheet ability |  | Gung-ho Executioners | 1 | not measured | X7 | M209 | Leman Russ Executioner |
| 207 | datasheet ability |  | Line-breaker | 1 | not measured | X7 | M209 | Leman Russ Demolisher |
| 208 | datasheet ability |  | Mobile Command Vehicle | 1 | not measured | X7 OR3 | M209 | Chimera |
| 209 | datasheet ability |  | Mount Up! | 1 | not measured | X7 | M209 | a rule's embark of a selected unit (D-189) |
| 210 | datasheet ability |  | Rapid Deployment | 1 | not measured | X7 | M209 | Taurox |
| 211 | datasheet ability |  | Rapid Strike Vehicle | 1 | not measured | X7 FD1 | M209 | Centaur RSV |
| 212 | datasheet ability |  | Reinforced Cover | 1 | not measured | X7 CV1 | M209 | Aegis Defence Line (waits for LA5's footprint) |
| 213 | datasheet ability |  | Rolling Fortress | 1 | not measured | X7 CV1 | M209 | Baneblade |
| 214 | datasheet ability |  | Suppression Bombardment | 1 | not measured | X7 | M209 | Wyvern |
| 215 | datasheet ability |  | Tank-killer | 1 | not measured | X7 | M209 | Leman Russ Vanquisher |
| 216 | datasheet ability |  | Titan-killer | 1 | not measured | X7 | M209 | Shadowsword |
| 217 | datasheet ability |  | Transport Support | 1 | not measured | X7 CN4 | M209 | Taurox Prime |
| 218 | datasheet ability |  | Tremor Quake | 1 | not measured | X7 | M209 | M181's Thundershock form (targets as targeted) |
| 219 | datasheet ability |  | Unstable Payload | 1 | not measured | X7 DD1 | M209 | Cyclops Demolition Vehicle |
| 220 | datasheet ability |  | Urban Warfare | 1 | not measured | X7 AT3 | M209 | Leman Russ Eradicator |
| 221 | datasheet ability |  | Vox-net | 2 | not measured | X7 OR3 | M209 | Leman Russ and Rogal Dorn Commanders |
| 222 | datasheet ability |  | Withering Hail | 1 | not measured | X7 | M209 | Leman Russ Exterminator |

## BSData's Orders profiles (X9)

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record | Note |
|---:|---|---|---|---:|---|---|---|---|
| 223 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Commissar Graves |
| 224 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Commissar |
| 225 | datasheet ability |  | Orders | 4 | not measured | X9 OR2 | M207 | Cadian Command Squad, Catachan Command Squad, Krieg Command Squad, Militarum Tempestus Command Squad |
| 226 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Lord Solar Leontus |
| 227 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Gaunt’s Ghosts |
| 228 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Commissar Graves on Foot |
| 229 | datasheet ability |  | Orders | 1 | not measured | X9 X2 | M201 | Front-line Commander [Crucible] |
| 230 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Commissar Yarrick |
| 231 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Ursula Creed |
| 232 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Lord Marshal Dreir |
| 233 | datasheet ability |  | Orders | 1 | not measured | X9 X2 | M201 | Sentinel Commander [Crucible] |
| 234 | datasheet ability |  | Orders | 1 | not measured | X9 OR2 | M207 | Cadian Castellan |
| 235 | datasheet ability |  | Orders | 2 | not measured | X9 X7 OR2 | M209 | Leman Russ Commander, Rogal Dorn Commander |

## BSData's Hero of Hades Hive profiles (X9)

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record | Note |
|---:|---|---|---|---:|---|---|---|---|
| 236 | datasheet ability |  | Counterstrategist | 1 | not measured | X9 ST3 CN4 | M207 | Commissar Yarrick's Hero of Hades Hive; shooting at a selected unit; not targeted with Fire Overwatch this phase |
| 237 | datasheet ability |  | Decisive Command | 1 | not measured | X9 OR3 | M207 | Commissar Yarrick's Hero of Hades Hive |
| 238 | datasheet ability |  | Inspiring Hero (Aura) | 1 | not measured | X9 | M207 | Commissar Yarrick's Hero of Hades Hive |

## Abilities on non-weapon wargear (X10)

| # | Kind | Detachment | Rule | Keys | Reader | Cases | Record | Note |
|---:|---|---|---|---:|---|---|---|---|
| 239 | wargear ability |  | Alchemyk Counteragents | 1 | not measured | X10 | M209 | Krieg Command Squad |
| 240 | wargear ability |  | Brute Shield | 3 | not measured | X10 X2 | M201 | Augmented Bone 'Ead [Crucible], Front-line Commander [Crucible], Sentinel Commander [Crucible] |
| 241 | wargear ability |  | Brute Shield | 2 | not measured | X10 | M209 | Bullgryn Squad, Ogryn Bodyguard |
| 242 | wargear ability |  | Command Rod | 1 | not measured | X10 OR4 | M207 | Militarum Tempestus Command Squad |
| 243 | wargear ability |  | Dauntless Veteran | 3 | not measured | X10 X2 | M201 | Augmented Bone 'Ead [Crucible], Front-line Commander [Crucible], Sentinel Commander [Crucible] |
| 244 | wargear ability |  | Extra Armour | 3 | not measured | X10 X2 | M201 | Augmented Bone 'Ead [Crucible], Front-line Commander [Crucible], Sentinel Commander [Crucible] |
| 245 | wargear ability |  | Fire Coordinator | 3 | not measured | X10 X2 | M201 | Augmented Bone 'Ead [Crucible], Front-line Commander [Crucible], Sentinel Commander [Crucible] |
| 246 | wargear ability |  | Martial Zealot | 3 | not measured | X10 X2 | M201 | Augmented Bone 'Ead [Crucible], Front-line Commander [Crucible], Sentinel Commander [Crucible] |
| 247 | wargear ability |  | Master Vox | 4 | not measured | X10 OR3 | M207 | Cadian Command Squad, Catachan Command Squad, Krieg Command Squad, Militarum Tempestus Command Squad |
| 248 | wargear ability |  | Medi-pack | 2 | not measured | X10 | M209 | two texts (PLATOON models; Tempestus Scions models) |
| 249 | wargear ability |  | Medi-pack | 1 | not measured | X10 | M209 | two texts (PLATOON models; Tempestus Scions models) |
| 250 | wargear ability |  | Melta mine | 1 | not measured | X10 | M209 | Kasrkin |
| 251 | wargear ability |  | Noble Steed | 3 | not measured | X10 X2 | M201 | Augmented Bone 'Ead [Crucible], Front-line Commander [Crucible], Sentinel Commander [Crucible] |
| 252 | wargear ability |  | Regimental Standard | 4 | not measured | X10 | M209 | Cadian Command Squad, Catachan Command Squad, Krieg Command Squad, Militarum Tempestus Command Squad |
| 253 | wargear ability |  | Remote mine | 1 | not measured | X10 | M209 | Krieg Combat Engineers |
| 254 | wargear ability |  | Servo-scribes | 1 | not measured | X10 OR3 | M207 | Krieg Command Squad |
| 255 | wargear ability |  | Slabshield | 3 | not measured | X10 X2 | M201 | Augmented Bone 'Ead [Crucible], Front-line Commander [Crucible], Sentinel Commander [Crucible] |
| 256 | wargear ability |  | Slabshield | 1 | not measured | X10 | M209 | Bullgryn Squad |
| 257 | wargear ability |  | Slabshield | 1 | not measured | X10 | M209 | Ogryn Bodyguard |
| 258 | wargear ability |  | Vox-caster | 1 | not measured | X10 | M209 | two texts (a full stop apart) |
| 259 | wargear ability |  | Vox-caster | 2 | not measured | X10 | M209 | two texts (a full stop apart) |
| 260 | wargear ability |  | Vox-relay beacon | 1 | not measured | X10 OR3 | M207 | a token at the start of the battle (D-187) |
| 261 | wargear ability |  | Death Korps of Krieg Medi-pack | 1 | not measured | X10 | M209 | Death Korps of Krieg; returns models (D-151's form); added by M201 part 3 (D-231 section 7), once the datasheet's wargear is selectable |
