# Bot arena and the identity set

Moved from `CLAUDE.md` in M84; rewritten for one bot in M85 (D-085). `CLAUDE.md` keeps a pointer here; read this file
when the task needs it.

There is one bot (Normal, D-085). Easy, Hard and the hidden regression levels are in git under the tag
`bots-three-levels`.

Bot strength is measured with the Release arena: `cmake --build --preset release --target wh40k_bot_arena`, then
`.\build\default\src\ai\Release\wh40k_bot_arena.exe --games 200`. Flags:
- `--games`, `--scenario`, `--seed`, `--step-cap` (default 5000 steps; a Strike game takes about 300).
- `--per-game 1`: one line per game with hashes of its actions, final state and decision trace, for proving play
  unchanged (M54).
- `--trace <seed>`: one game's bot decisions with their reasons and times.
- `--root <dir>` (M143, D-145): the repo whose `data/` the arena reads (default the source tree it was built from),
  e.g. a copy after a data swap (`tools/fetch_bsdata.py --swap`); relative file arguments are tried in the working
  directory first, so run it from that copy.
- `--weights key=value,...` sets the move score's weights (`normal::MoveWeights`) for both sides, and `--weights-a` /
  `--weights-b` for one side, applied in the order given (D-085). The keys are `delay`, `survival`, `edge`, `coherency`,
  `approach`, `cohesion`, `follow` and `approach_alone`; any other key exits 2. The header line names each side's weights
  ("default" when none are given). M87 (D-086) adds `objective`, `objective_approach` and `objective_fire`: the objective
  terms, the approach to an area and the shooting at enemy holders, under a mission only; with all three 0 a mission
  game plays exactly as at M86. M89 (D-090) adds `cover`, 0 to 1 (another value exits 2): how far the move
  score believes what terrain does to its shots, on a battlefield with terrain only. At 0 a terrain game plays exactly
  as at M88, so the M88 bot is `--weights-a cover=0` (or `--weights-b`). M91 (D-092) adds five keys, all 0 by default
  (none measured better, so the bot at the defaults is the M90 bot): `plan_terrain` and `aim_terrain` (0 to 1: terrain in
  the army plan and the shooting aim's reply), `hold_fire` (0 or 1: holding fire to stay hidden, 13.09),
  `objective_charge` and `objective_fight` (0 or more, x `objective`: the objective terms in charges and in pile-ins
  and consolidations). Any other value exits 2. The features on: `--weights
  plan_terrain=1,aim_terrain=1,hold_fire=1,objective_charge=1,objective_fight=1`. M93 (D-094) adds `gone_to_ground`
  (0 or 1, default 0: measured +8 games in 400, not better): 13.11.01 in the move score's guess of the enemy's reply.
  M95 (D-096) adds `command_reroll` and `insane_bravery` (0 or 1 each): the bot plays Command Re-roll (15.02) and
  Insane Bravery (15.04). With both 0 its session declines every reaction window for it, so it never sees one.
  `command_reroll` defaults to 1 (measured +44 games in 400), `insane_bravery` to 0 (+8, not better). M96 (D-097) adds
  `fire_overwatch`, `heroic_intervention` and `counteroffensive` (0 or 1 each): the opponent-turn stratagems (15.08 with
  15.09's snap shot, 15.11, 15.12). The session declines a window that offers the bot only stratagems whose key is 0,
  so at 0 it never sees one. `fire_overwatch` defaults to 1 (measured +26 games in 400), `heroic_intervention` and
  `counteroffensive` to 0 (+2 and +0, not better). M97 (D-099) adds `explosives` and `crushing_impact` (0 or 1 each):
  the own-turn stratagems that end in mortal wounds (15.05 at the Shoot decision, 15.06 just after a charge move). At 0
  the session hides Explosives' answers from the bot (`GameSession::legal_offered`; the bot's own list leaves them out
  too) and declines Crushing Impact's window, so the bot never sees either. Both default to 0 (Explosives measured +6
  games in 400, Crushing Impact -10, both -4: not better). M98 (D-100): with `crushing_impact` at 1 the charge planning
  also prices Crushing Impact at each planned charge move's end (measured again: -8, both -2; still 0). M106 (D-108)
  adds `scout` and `infiltrate` (0 or 1 each). `scout` (default 1, measured +34 games in 400): the bot plans each scout
  move of the Resolve Pre-battle Abilities step (24.32) with its Normal-move planner when its side takes the first
  turn; at 0, or going second, its session skips every one for it (the lowest unit id first, as an older file's
  conversion), so it never sees the step. `infiltrate` (default 0, measured -34): an Infiltrators unit that isn't a
  long-range shooter is set up past its zone towards the enemy. M107 (D-109) adds `attach` (0 or 1): the bot's Muster
  Armies step (`ai/attach_plan.hpp`): before a custom battle (`--army-a` / `--army-b`, `--random-armies`) it attaches
  each leader and support unit its list leaves free to the eligible bodyguard with the most points (ties: the first),
  keeping the list legal; at 0 the list plays as given. A fixed `--scenario` has its own attachments (`"attached_to"`).
  Default 1 (measured +52 games in 400 on the stock lists' custom battle).
  M109 (D-111) adds `secured` (0 or 1): the move score's objective terms read secured objectives (14.03) and count an
  objective the moving unit will control at the end of its Movement phase as secured when it has a rule timed then. It
  changes nothing in a scenario with no rule that secures objectives (every shipped one). Default 0 (measured -2 games
  in 400 on `tests/data/scenarios/m109_secure_objectives_44x60.json`, the objective scenario with a test-only rule for
  BATTLELINE units).
  M110 (D-112) adds `reserves` and `rapid_ingress` (0 or 1 each). `reserves`: before a custom battle (the army and
  random-armies runs), after `attach`, the side's units whose every model has 24.09 Deep Strike go into strategic
  reserves while the list stays legal (`ai::place_reserves`). `rapid_ingress`: 15.07 Rapid Ingress at the end of the
  enemy's Movement phase. Whatever the keys, a bot brings any unit in reserves in by its ingress move. Both default to
  0 (`reserves` measured -30 games in 400 on the stock lists' custom battle; `rapid_ingress` 0 in 400 with the other defaults, as Fire Overwatch, checked first, always took the window, and +2 in 100 with
  Fire Overwatch off).
  M111 (D-113) adds `ride` (0 or 1): riding in transports. Whatever the key, a bot answers every transport decision (its
  embarked units disembark at their first chance after its units on the battlefield have moved, never by a Combat
  Disembark; a set-up at the engine's proposal; an emergency disembark at the engine's plan; no Firing Deck weapon). At
  1 an embarked unit stays aboard while its TRANSPORT is more than 12" from every enemy unit, and a unit that ends a move
  more than 12" from every enemy unit embarks within a TRANSPORT it can. Default 0 (measured -102 games in 400, 28
  against 130, on the fixture below, all clean). No shipped scenario, stock list or faction has a TRANSPORT; the
  measuring scenario is the test-only `tests/data/scenarios/m111_ride_44x60.json`.
  M112 (D-114) adds `epic_challenge` and `smokescreen` (0 or 1 each): 15.03 Epic Challenge just after one of its
  CHARACTER units is selected to fight (on its CHARACTER model with the most melee attacks, when an enemy unit of two or
  more models with a CHARACTER model is within 5"), and 15.10 Smokescreen at the start of the enemy's Shooting phase (on
  its first SMOKE unit). At 0 the session declines both windows for it. Both default to 0 (D-092's head-to-head:
  `epic_challenge` +0 in 400 on the terrain scenario, 200-200; `smokescreen` -16, 184-216, on the test-only
  `tests/data/scenarios/m112_smokescreen_terrain_44x60.json`, the terrain scenario with a stand-in SMOKE vehicle per
  side: no shipped datasheet has the keyword).
  M113 (D-115) adds `take_to_the_skies` and `surge` (0 or 1 each). Whatever the keys, a FLYING unit with Hover always
  takes to the skies (it costs nothing), and every other declaration stays on the ground. `take_to_the_skies`: a FLYING
  unit without Hover plans its normal and fall-back moves both ways (on the ground; taking to the skies, 2" less, its FLY
  models through models and terrain) and keeps the better. `surge`: a surge move offered to it (21.01) is made at the
  closest enemy unit by the charge's auto move (D-056); at 0 every offer is declined. Both default to 0
  (`take_to_the_skies` measured -8 games in 400, 196-204, on the terrain scenario with `--stand-in "Chaos
  Lord=keyword:Fly" --stand-in "Hive Tyrant=keyword:Fly"`; `surge` measured -16 games in 400, 192-208, on the test-only
  `tests/data/scenarios/m113_surge_terrain_44x60.json`, the terrain scenario with a surge rule for BATTLELINE units). No
  shipped datasheet has FLY, Hover or a surge ability.
  M134 (D-136) adds `mission_forecast` (0 or 1): in a mission-pack game the objective terms, the army plan's areas, the
  approach and the shooting at holders read each objective's VP from the mission's cards (`core/rules/scoring_forecast.hpp`:
  the VP the active cards would score with the side controlling it, less with nobody, at the scorings as this turn and
  as the next one end), and one VP is worth 25 points. At 0 a mission-pack game plays as at M133 (D-084's per-objective
  VP, none there: kills only). Any other game plays the same either way. Default 1
  (measured +106 games in 300, 202-96 with 2 draws, over the matrix twice with the key off for each side in turn; better
  on every family).
  M156 (D-162) adds `purpose` (0 or more, default 0.2) and `aggression` (0 to 1, default 0.5): a unit the army plan
  gives no group, area set or lone approach heads for the closer, in turns, of its closest enemy unit and the nearest
  objective with VP its side doesn't control (x `purpose` per turn saved); and the move score's line counts the unit's
  own losses, and its survival term, x (1 - `aggression`) (the Aggressive preset). Both 0: the M155 bot. Kept on by the
  user's priority for M156 (an active opponent), not D-092's margin: 207-193 in 400 on the objective scenario (D-092's
  procedure) and 166-133 (1 draw) in 300 over the matrix against the M155 bot, with about half the idle
  unit-turns. M156 also adds the idle unit-turns: the summary's "idle unit-turns (M156), per game" line and the end of
  the `--per-game` line, " idle a/b" (a unit at the end of its own turn more than 12" from every enemy unit and objective
  that neither shot nor was selected to fight). Compare a `--per-game` line of an older binary without that field.
- `card_picks`, `card_positions`, `hold_denial`, `shooter_charge` (M156b, D-182; each 0 or 1, `card_positions` and
  `hold_denial` 0 or more): a mission card's selection by forecast, the move score's VP for cards that count units by
  where they stand, the area sets counting the VP an area denies, and a shooting unit charging only when the charge pays
  more; each changes nothing outside a mission-pack game's cards. All four are on: `card_picks` and `card_positions` by
  D-182's measurement, `hold_denial` and `shooter_charge` since M156c by the user's standard (D-186: judged by how the
  bot plays; the arena a guard against clearly weaker or slower). The proof that nothing else changed: the thirteen identity runs at 40 games at the defaults
  identical to the M173 binary (520 of 520, the vp field stripped), and the matrix at 15 identical with the four keys 0. M156b
  also ends the `--per-game` line with each side's total VP, " vp a/b" (0/0 without a mission): compare a line of an
  older binary without that field.
- `set_build`, `late_cards` (0 or more each) and `keep_holders` (0 or 1) (M156d, D-188): an objective not held worth its
  share of a set, the end of the battle's scorings x late_cards, and a unit alone on an objective worth VP kept out of
  the attack groups; each changes nothing outside a mission-pack game's cards. On at 1, 0.5 and 1 by D-186's standard.
- `ranks` (0 or more, D-194): the move score's shape term, `- ranks x line_share` for a unit of five models or more out
  of combat (0 for two ranks or deeper facing the closest enemy unit, 1 for one long line), and above 0 two-rank
  candidates wherever a line abreast was offered. Default 0.05 by D-186's standard; at 0 the bot plays as before. The
  summary's line "units in a line at their turn's end (D-194)" counts, per side, its units of five or more out of combat
  at the end of its turn and of them those in a line (`line_share` 0.75 or more).
- `--stand-in <unit name>=<ability>` (M106, repeatable): every unit of that name (set up or waiting) gets that core
  ability as a stand-in, e.g. `--stand-in Genestealers=Infiltrators`, for measuring a key no datasheet exercises. M113
  (D-115): `<unit name>=keyword:<KEYWORD>` gives it that keyword instead (e.g. `"Hive Tyrant=keyword:Fly"`).
- For custom battles instead of `--scenario` (M72, M74): `--army-a <file>` / `--army-b <file>` (army lists),
  `--random-armies 1` (a random legal army per side, drawn from each game's seed), `--first A|B` and `--deploy auto|hand`
  (hand: the bots set the units up in the deployment step). M116 (D-118): `--battle-size incursion|strike_force` (default
  incursion) draws the random armies at that size (25.03: 1000 or 2000 points and its unit limits), and a side not given
  by `--army-a` / `--army-b` takes the other faction's stock list for that size; with `--scenario` it exits 2.
  M141 (D-143): `--army-a` / `--army-b` also take a roster exported by New Recruit or BattleScribe (a `.ros`, a `.rosz`
  or New Recruit's JSON, told by its extension or first bytes), imported into a format-2 list of the export's faction
  (any faction catalogue; the entries it can't place are printed to stderr, and the list must be legal), e.g.
  `--army-a tests/data/rosters/m141_legal_strike_force.rosz --battle-size strike_force`.
  M145 (D-147): `--army-rules 1` (with these, `--mission-pack` or `--soak`) has the battles carry each side's rules
  inventory, as the builder's "Army rules" checkbox does; since M146 (D-148) with the records of the rules it applies
  (Synapse, Onslaught, Guardian Organism, Stabilisation Talons and the enhancements' records), which change play.
  Since M147 (D-149) and M148 (D-150) with their re-rolls and triggered rules: the bot declines every optional use
  (`UseRule`) until M154 and answers a rule's selection or choice with the first listed (Focus of Hatred's focus, Death
  Scream's unit). M148's sanity games (Debug, the stock lists, `--army-rules 1 --games 2`, Incursion both ways and
  Strike Force) all finished with 0 rejected, 0 reverted and 0 fallbacks.
  Since M149 (D-151) with the faction stratagems (Let the Galaxy Burn, Endless Swarm, ...) and 15.01.01's cost changes
  (Lord of Chaos, Will of the Hive Mind): the bot declines every faction stratagem and every discounted answer until
  M154 (its core ten as before) and answers a heal's or a returned model's decision with the first listed. M149's
  sanity games (the same runs) all finished with 0 rejected, 0 reverted and 0 fallbacks.
  Since M150 (D-152) with the moves out of sequence (Skulking Horrors, Millennia of Experience, Overrun's Normal move
  instead of a consolidation), Bringers of Despair, Eager for Vengeance and Alien Cunning's redeploy step: the bot
  declines each optional use and faction stratagem, never takes the Normal move instead, and stops redeploying at once
  (the first listed answer). M150's sanity games (the same runs: `--army-a`/`--army-b` the stock lists, `--first A` and
  `--first B` at Incursion, two games each, and one Strike Force game) all finished with 0 rejected, 0 reverted and 0
  fallbacks.
  Since M151 (D-153) with every rule of the four stock lists (Hyper Adaptations, Predatory Imperative, Death Frenzy,
  Black Crusade, the Tyrannofex's Damaged): the bot takes the first listed hyper adaptation, declines Death Frenzy,
  Black Crusade and Predatory Imperative until M154, and rolls a fight on death's D6 when it comes. M151's sanity games
  (the same runs) all finished with 0 rejected, 0 reverted and 0 fallbacks.
  M154 (D-156) adds five keys (0 or 1 each) and `rule_samples` (1 or more, whole): `army_rule_odds` (the bot's
  hypothetical volleys, threat ranges and snapshots read the records in play: their attack effects, granted abilities,
  cover and A, Feel No Pain, the real app 24.39 Damaged, the state forms of T, Sv and M, a mandatory re-roll of 1s),
  `rule_uses` (the chooser, `normal/rule_chooser.hpp`, answers a record's optional use), `faction_stratagems` (it weighs
  the faction stratagems: a window's, the Shoot step's, the Consolidate step's), `stratagem_discounts` (it takes a
  15.01.01 cost change) and `rule_choices` (it answers a triggered rule's choice and selection); `rule_samples` is its
  playouts per answer (default 8). Each changes nothing in a game without army rules. D-092's keep rule on the stock
  Incursion lists with `--army-rules 1` (each key off alone against the full set, the bot on side A and on side B,
  `--first A` and `--first B`, 100 games each, seeds 1-100; the full set's wins against the key-off bot's, 400 games):
  `army_rule_odds` 218-182 (+36), `rule_uses` 215-185 (+30) and `faction_stratagems` 216-184 (+32) default to 1;
  `stratagem_discounts` 200-200 (+0) and `rule_choices` 200-200 (+0) to 0. The full set against all five off (the M153
  bot): 236-164 (+72). Per run (full-off): `army_rule_odds` key off on A 85-15 (A first) and 78-22 (B first), on B 31-69
  and 24-76; `rule_uses` 85-15, 79-21, 21-79, 30-70; `faction_stratagems` 85-15, 74-26, 22-78, 35-65;
  `stratagem_discounts` 85-15, 76-24, 14-86, 25-75; `rule_choices` 85-15, 73-27, 15-85, 27-73; all five 86-14, 76-24,
  37-63, 37-63 (the Tyranids win most games either way). All 2,400 games finished clean (0 rejected, 0 reverted, 0
  fallbacks); decision time p95 18-42 ms per run, max 1.8 s. The bot with every core stratagem key off has its windows
  declined by its session as before (`BotConfig::plays_stratagems` is unchanged), so these keys act in windows only for
  a bot with a core key on, as the default bot.
  M169 (D-176) adds `chooser_turn` and `rule_positions` (0 or 1 each): `chooser_turn` makes the chooser's playouts last
  to the end of the turn and through the next Command phase (stopping at the next turn's Movement phase), every unit
  shooting in them, so a rule whose payoff comes later in the turn shows it; `rule_positions` answers D-175's decisions
  (a rule's set-up scored as an ingress arrival, a rule's marker farthest from the enemy, a rule's surge move made).
  Each changes nothing in a game without army rules. Measured as M154's keys (each off alone against the full set of
  seven, 400 games; `rule_positions` on random Chaos Space Marines against Tyranids rosters at Incursion, the rest on
  the stock lists): `chooser_turn` 199-201 (-2), `stratagem_discounts` 203-197 (+6), `rule_choices` 201-199 (+2),
  `rule_positions` 195-205 (-10). The stock lists are too lopsided for 400 games to tell much (the Tyranids win 93-96 of
  100), so the user's priority (D-162) decides: a key that makes the bot play more of its rules is on unless clearly
  worse (20 games down in 400), any other keeps D-092's rule. `chooser_turn` 1 (six traced games: 183 rule uses against
  159, Black Crusade 12 times against none), `stratagem_discounts` 1 (137 stratagems used against 116), `rule_choices`
  0, `rule_positions` 1. 1,598 of the 1,600 games finished clean (the other two are one game, where the bot's movement
  code reset a Fall Back with Desperate Escape, D-018, and made it again; the key never came up in it). The turn horizon
  about doubles the bots' thinking at Strike Force (p95 0.7 s against 0.33 s, max 9.5 s against 5.5 s; D-176 section 6).
  M202 (D-232) adds `orders` (0 or 1): every rule that issues Orders used, each Order to the unit that gains the most
  from it now (read from the Order's blocks), and to every other unit it can also be issued to; it changes nothing in a
  game without Orders (no shipped record has them until M207), so it is on by the user's priority (D-162) unmeasured.
  M211a (D-241) adds `target_marker`, `attack_facts` and `unlock_targets` (0 or 1 each), all 1: a target marker placed
  where next turn's missile is worth most and the missile counted at every unit it hits; M203's attack facts (half range,
  cover) and the records' dice in the odds; a stratagem that lets engaged units be targeted weighed with the shot it
  unlocks. Each changes nothing in a game without army rules, and the bot at 0 for all three is M210's but for D-241's
  fallback fixes.
  Since M86 (D-084) these battles play the objective mission, its block read from
  `data/scenarios/incursion_objectives_44x60.json`, as custom battles do in the client. `--mission <scenario file>`
  (M87) reads the block from another scenario instead (for tuning the mission's numbers), or since M118 (D-120) from a
  mission file (`data/missions/house_d084.json`: the same block with typed objectives and a name); with `--scenario` it
  exits 2.
  M93 (D-094): with `--terrain` and no `--mission` the block is read from the terrain file (its objectives are its
  terrain areas; the objective scenario's are 14.01.01 markers, which no terrain area can be).
  `--terrain <scenario file>` (M88, D-087) fights these battles over that scenario's terrain block (e.g.
  `data/scenarios/incursion_terrain_44x60.json`, whose areas link to the mission's objectives); without it the
  battlefield is bare as before, and with `--scenario` it exits 2 (a scenario has its own terrain).
- Mission-pack games (M134, D-136): `--mission-pack <a>,<b>[,<layout 1-3>]` plays a custom battle on the mission pack
  (M133's `mission_pack_battle_scenario`): Side A's and Side B's force dispositions (`take_and_hold`, `purge_the_foe`,
  `reconnaissance`, `priority_assets`, `disruption`) and one of the matchup's three layouts (default 1); the matrix gives
  each side's primary, the layout the battlefield, objectives and terrain; the roll-offs, the secondaries and five
  battle rounds are played (M126-M128). `--matrix 1` instead plays game n on pairing n mod 25 (Side A
  `kForceDispositions[p / 5]`, Side B `[p % 5]`) and layout (n / 25) mod 3 + 1, so 75 games cover every pairing on
  each of its layouts. Both take `--army-a` / `--army-b` (default: the stock lists, Chaos Space Marines for A and the
  Tyranids for B, at `--battle-size`), `--weights` and `--per-game`; with `--scenario`, `--random-armies`, `--first`,
  `--deploy`, `--mission` or `--terrain` they exit 2.

- Random rosters of any faction (M142, D-144): `--random-armies 1 --faction-a <id|any> --faction-b <id|any>` draws each
  game a random legal format-2 roster (`core::random_roster_army`) of that faction per side (an id of the faction index,
  e.g. `orks` or `imperium_blood_angels`; `any`, or a side not given, a drawable faction per game from its seed, never
  the other side's), at `--battle-size`, on the house mission with `--deploy`, `--terrain` and `--mission` as before;
  `--mission-pack roster[,<layout 1-3>]` plays them on the pack with the dispositions their rosters record (default
  layout seed mod 3 + 1). Without `--faction-a` / `--faction-b`, `--random-armies 1` is D-079's two factions exactly as
  before. `--soak 1` runs the soak (`ai/soak.hpp`): every faction's random roster (`--battle-size`, default
  strike_force) built, written to `--soak-dir` (default `<temp>/vibehammer_soak`), read back and played against the next
  faction's on the house mission and on the pack, one line per faction (its roster, or why it isn't drawn) and per game,
  the datasheets left out for Phase 4 (`left out ...`) and a summary (M144, D-146: a roster's line ends with
  `unverified: N (the first)` when BSData's unknown category limits cover its units, and the summary counts them); `--games N` rounds (default 1), `--soak-only
  <id,...>`, `--soak-missions house|pack|both`; it exits 1 unless every row is clean. A Strike Force round takes about 2.5
  minutes in Release.

It exits 1 on any rejected action, reverted move or unfinished game, and 2 on a bad flag (`--a` / `--b` included: they
went with the levels).

The bot scenarios are `data/scenarios/bot_termagants_first.json` and `bot_20_termagants.json` (M44), and the
several-unit `strike_44x60.json` (M53) and `rosters_44x60.json` (M67). The objective scenario
`incursion_objectives_44x60.json` (M86, D-084) is the rosters plus the mission. Since M87 (D-086) the bot plays for the
objectives there and in custom battles; with the objective weights 0 it plays the objective scenario exactly as the
rosters (the same actions, game for game), as at M86. With one unit per side the bot plays exactly as
before M56; the roster work (M68, D-077) is gated on facts the older scenarios don't have, such as the points rule, mixed
loadouts, [HAZARDOUS], MONSTERS and units over 20 wounds. Every Teamwork behaviour (M78–M83, D-083) is off with one unit
a side.

## The identity set

M145 (D-147) moved the bot's odds onto core's modifier pipeline (`attack_values`, the same values the engine uses):
the hit and wound cache (`odds.hpp`) now keys each entry on the whole attack profile and the target's T, not on a
hand-picked tuple; the values are identical, and the identity set stayed identical to the M144 binary.

A bot change that should not change play must keep the `--per-game` lines (`game ...`, everything but the timing line)
identical, before and after, for 200 games each of:
- V1 (`v1_skirmish.json`), `bot_termagants_first.json`, `bot_20_termagants.json`, `strike_44x60.json` and
  `rosters_44x60.json`;
- `--random-armies 1`, and `--random-armies 1 --deploy hand`;
- `--army-a tests/data/armies/m73_chaos_space_marines.json --army-b tests/data/armies/m73_tyranids.json`.

Run the old and the new Release arena on the same flags (keep a copy of the old exe) and `diff` the `game` lines. M85
proved its changes this way: all 1,600 games identical.

M86 (D-084) made the random-armies and army-list battles play the mission. Their `actions` and `trace` hashes stayed
identical, but their `state` hashes and results changed, so the M86 binary is the new reference for those three runs.
Add `incursion_objectives_44x60.json` to the set from M86 on.

M87 (D-086) changes play only under a mission. The proof that nothing else changed: V1, both bot scenarios, Strike and
the rosters at the default weights, and the four mission runs (the objective scenario, random armies auto and hand, the
M73 lists) with `--weights objective=0,objective_approach=0,objective_fire=0`, all identical to the M86 binary (M87:
1,800 of 1,800 games). With the default weights the M87 binary is the reference for the four mission runs.

M88 (D-087–D-089) changes nothing without terrain. All nine runs (the eight above and the objective scenario) at the
default weights were identical to the M87 binary (1,800 of 1,800 games). The M88 binary is the next reference. The
terrain scenario (`incursion_terrain_44x60.json`) and the terrain runs (`--terrain`) are new; M89 changes them on
purpose.

M89 (D-090) changes play only on a battlefield with terrain. The proof: the nine runs above at the default weights,
and the four terrain runs (the terrain scenario with `--first A` and with `--first B`, `--random-armies 1 --terrain
data/scenarios/incursion_terrain_44x60.json` with `--deploy auto` and `--deploy hand`) at `--weights cover=0`, all
identical to the M88 binary. At the default weights the M89 binary is the reference for the four terrain runs; add
them to the set from M89 on.

M90 (D-091) changes the rules under a mission (12.08 Objective Consolidation) and makes the flamers selectable (24.18
[IGNORES COVER]), so the random armies draw them. The proof that nothing else changed: V1, both bot scenarios, Strike
and the rosters (no mission, no flamer) identical to the M89 binary (M90: 1,000 of 1,000 games). Every mission run (the
objective scenario, the terrain runs, the M73 lists) and every `--random-armies` run changes on purpose; the M90 binary
is their reference. The M89 identity step "the terrain runs at `cover=0` as the M88 binary" no longer holds under M90's
rules (`M89_Regression` pins the M88 bot's game under M90's rules instead).

M91 (D-092) changes no play at the defaults (its five keys default to 0). The proof: all thirteen runs above (V1, both
bot scenarios, Strike, the rosters, the objective scenario, the terrain scenario with `--first A` and `--first B`,
random armies auto and hand, with and without `--terrain`, the M73 lists) at the defaults are identical to the M90
binary, and the M90 binary stays the reference for every run. The head-to-head procedure for a feature (as M89's and
M91's): the variant with `--weights-a <keys>` against the reference with `--weights-b <keys at 0>` and the reverse, each
with `--first A` and `--first B`, 100 games each (seeds 1–100); one standard deviation is about 10 games in the 400.

M94 (D-095) makes every dice roll a step of its own in a `GameSession` (the arena plays through one: the session makes
both bots' rolls), so each game's `steps` and `actions` change by construction, and nothing else may. The proof: all
thirteen runs above, 200 games each (2,600 games), identical to the M93 binary in every field but `steps` and `actions`
(every `state` and `trace` the same; every game has more steps). From M94 on, compare the per-game lines without those
two fields against an older binary, or whole against the M94 binary, which is the reference for every run. The M91,
M89 and M87 pins re-pinned `actions` only (`M78_Arena`'s whole line its steps too). The bot's simulations roll inline
(`apply_action`), so its decisions do the same work as before.

M95 (D-096) adds a step for each reaction window the session declines for a bot whose stratagem keys are off (at the
defaults, every window), and rolls a random D per attack, so `steps` and `actions` change again and nothing else may.
The proof: all thirteen runs, 200 games each (2,600 games), with both stratagem keys off are identical to the M94
binary in every field but `steps` and `actions` (every `state` and `trace` the same; no game has fewer steps). The
M91, M89 and M87 pins re-pinned `actions` only (`M78_Arena`'s whole line its steps too).

M99 (D-101) implements [ANTI-X Y+], [DEVASTATING WOUNDS], [MELTA X] and [LANCE], so the weapons with them can be picked
and the random armies draw them. No shipped scenario and no stock or M73 list equips one, so the proof that nothing else
changed is the nine runs with fixed loadouts (V1, both bot scenarios, Strike, the rosters, the objective scenario, the
terrain scenario with `--first A` and `--first B`, the M73 lists): 200 games each, identical to the M98 binary in every
field (1,800 of 1,800 games). The four `--random-armies` runs (auto and hand, with and without `--terrain`) change on
purpose; the M99 binary is their reference (each 200 of 200 clean).
From M99 on, each milestone that makes a weapon ability usable changes the random-armies runs again; the nine fixed runs
stay the identity set for them.

M100 (D-102) implements [LETHAL HITS], [PSYCHIC], [CLEAVE X], [ONE SHOT] and the keyword-conditioned abilities, which
frees the Balefire tome. The nine fixed runs are identical to the M99 binary in every field (1,800 of 1,800 games); the
four random-armies runs change on purpose and are clean (800 of 800). The M100 binary is their reference.

M101 (D-103) implements [INDIRECT FIRE] with Indirect Shooting and [PRECISION]. No datasheet in `data/units/` has
either, so all thirteen runs are identical to the M100 binary in every field (2,600 of 2,600 games).

M102 (D-104) implements a random [SUSTAINED HITS] and [RAPID FIRE] X, a melee weapon's random A and 24.23's choice with
[DEVASTATING WOUNDS]. No datasheet in `data/units/` has any of them, so all thirteen runs are identical to the M101
binary in every field (2,600 of 2,600 games).

M103 (D-105) makes the unit core abilities data and regenerates `data/units/`: four datasheets' ability names change
(the X of Deadly Demise and Scouts; the Genestealers' Stealth left out). No bot code reads an ability, but the per-game
`state` field hashes the final state's JSON, which holds the names. The proof: all thirteen runs, 200 games each, are identical to the M102 binary (on the M102 data) in every field but `state` (2,600 of 2,600; `state` the same in V1, both bot scenarios and Strike, which have none of the four datasheets), and the M102 binary run on the M103 data is identical to the M103 binary in every field (2,600 of 2,600). The M103 binary is the reference for every run.

M104 (D-106) resolves 24.12 Feel No Pain and 24.08 Deadly Demise. No datasheet has Feel No Pain; the Hive Tyrant,
Screamer-killer and Tyrannofex have Deadly Demise, so every game where one is destroyed rolls for it and plays on
differently. The proof that nothing else changed: V1, both bot scenarios and Strike (none of the three datasheets) are
identical to the M103 binary in every field (800 of 800 games). The nine runs with Tyranid MONSTERs change on purpose
and are clean (1,800 of 1,800: no rejection, revert, fallback or unfinished game); the M104 binary is their reference:
the games that change, of 200: rosters 192, objectives 189, terrain 166 and 163 (Side A, B first), random armies
75 and 83 (auto, by hand), with `--terrain` 51 and 53, the M73 lists 53.
The M87, M89 and M91 pins were re-pinned (all three fields). The `deadly_demise` key (0 or 1, default 0: 24.08's value
in the shooting aim and the charge planning) measured +4 in D-092's head-to-head on the terrain scenario (202 of 400),
under one standard deviation, so it stays off.

M105 (D-107) applies 24.33 Stealth, 24.24 Lone Operative and 24.13 Fights First as a datasheet ability, and the bot's
volleys and fight exchanges see them through core's queries (rules knowledge, no key). No datasheet in `data/units/`
has any of the three, so all thirteen runs, 200 games each, are identical to the M104 binary in every field (2,600 of
2,600 games), all clean. The M105 binary is the reference for every run.

M106 (D-108) adds the Resolve Pre-battle Abilities step after deployment (24.31 Scouts, 24.32 Scout Move): every game
with a Scouts unit wholly within its zone (the Genestealers' Scouts 8") meets it. With `scout` at 0 a bot's session
skips each scout move for it, a step of its own, so the proof that nothing else changed is: all thirteen runs, 200
games each (2,600 games), with `scout` at 0, against the M105 binary: every field but `steps` and `actions` identical
(every `state` and `trace`), all clean; V1, both bot scenarios, Strike and the M73 lists (no Genestealers: 1,000 games)
identical in every field, and the random-armies runs in the 90 games of 200 whose Tyranids drew no Genestealers;
1,240 games gained one or two steps (the rosters, the objective and both terrain runs 2 a game, the four random-armies
runs 145 each), none fewer. The M87, M89 and M91 pins re-pinned `actions` only.

M106's head-to-heads (D-092's procedure, 400 games each, every game clean). `scout`, first as a plain key, on the
terrain scenario: 211-189 (+22), but the Tyranids, the side with Genestealers, won 61 of 100 instead of 67 taking the
second turn and 64 instead of 47 taking the first, and at the defaults the identity runs where they take the second
turn lost many more (the rosters 73 to 56 wins of 200, the objective scenario 100 to 69, the terrain scenario with
Side A first 137 to 121). So the bot scouts only when its side takes the first turn: 217-183 (+34), on by default. At
the defaults only the games where a Scouts unit's side takes the first turn change on purpose (of the identity set,
the terrain scenario with Side B first: the Tyranids won 118 of 200 instead of 100; the other twelve runs play exactly
as at `scout=0`, all 2,600 games clean); the M106 binary at the defaults is the reference for every run, and
`--weights scout=0` plays the identity runs above. `infiltrate` on the stock armies set up by hand with
`--stand-in Genestealers=Infiltrators` (no datasheet has the ability): 183-217 (-34; the Tyranids won 45 instead of 51
and 57 instead of 68): off. The older bots' pins and the bot-game replays play without scout moves
(`without_stratagems()` and the M87, M89 and M91 configs turn `scout` off too).

M95's head-to-head (D-092's procedure on the terrain scenario, 400 games per variant against the bot playing no
stratagem) gave Command Re-roll +44 (222-178), Insane Bravery +8 (204-196) and both +46 (223-177). So Command Re-roll
is on by default and the default bot's games change on purpose: the M95 binary at the defaults is the reference for
every run, and `--weights command_reroll=0` plays the identity runs above. The older bots' pins and the bot-game
replays play without stratagems (`tests/ai/bot_configs.hpp`).

M96 (D-097) adds a step for each window that follows no roll (Fire Overwatch, Heroic Intervention, Counteroffensive),
declined by the session for a bot that doesn't play them, so `steps` and `actions` change again and nothing else may.
The proof: all thirteen runs, 200 games each (2,600 games), at `--weights command_reroll=0` are identical to the M95
binary at `command_reroll=0` in every field but `steps` and `actions` (every `state` and `trace` the same; 19,179 steps
added, no game with fewer). At the defaults every per-game field but `steps`, `actions` and `trace` is identical to the
M95 binary (every `state`): the default bot's session now declines Insane Bravery's windows itself, so its trace loses
those decline lines and gains none. The M78, M87, M89 and M91 pins re-pinned `actions` (and `M78_Arena`'s steps).

M96's head-to-head (D-092's procedure on the terrain scenario, 400 games per variant against the bot at M96's other
defaults) gave Fire Overwatch +26 (213-187), Heroic Intervention +2 (201-199), Counteroffensive +0 (200-200) and all
three +24 (212-188). So Fire Overwatch is on by default and the default bot's games change on purpose again: the M96
binary at the defaults is the reference for every run, and `--weights fire_overwatch=0` plays the default identity runs
above. The older bots' pins and the bot-game replays play without stratagems (`without_stratagems()` turns the new keys
off too).

M97 (D-099) adds a step for each Crushing Impact window (just after a MONSTER or VEHICLE ends a charge move in its own
Charge phase, with CP to spend) declined by the session for a bot whose `crushing_impact` key is 0, and hides Explosives'
answers from it, so `steps` and `actions` change and nothing else may. The proof: all thirteen runs, 200 games each
(2,600 games), at the defaults are identical to the M96 binary in every field but `steps` and `actions` (every `state`
and `trace` the same; 1,170 steps added, no game with fewer; `actions` changed in exactly the 696 games that gained a
step, none in V1, the two bot scenarios or Strike). The M89 and M91 pins re-pinned `actions` (the M89 terrain game and the
M91 objective game have such windows).

M97's head-to-head (D-092's procedure on the terrain scenario, 400 games per variant against the bot at M97's other
defaults) gave Explosives +6 (203-197), Crushing Impact -10 (195-205) and both -4 (198-202), every run clean. So both
keys stay off by default and the default bot plays as at M96: the M96 binary at the defaults stays the reference for every
run (`steps` and `actions` aside). `without_stratagems()` turns the new keys off too.

M98 (D-100) prices Crushing Impact in the charge planning only with `crushing_impact` at 1, so at the defaults nothing is
computed: all thirteen runs (2,600 games) are identical to the M97 binary in every field, `steps` and `actions` included.
Its head-to-head (the same procedure) gave Crushing Impact -8 (196-204) and both keys -2 (199-201), every run clean, so
both keys stay off, and the M97 binary at the defaults is the reference for every field from here.

M107 (D-109) adds attached units, formed from a list's or scenario's `"attached_to"`; no shipped scenario or stock list
has one. With `attach` at 0 all thirteen runs are identical to the M106 binary in every field (2,600 of 2,600 games),
all clean. `attach` measured +52 in 400 and is on by default: then the eight fixed-scenario runs are still identical
(1,600 games), and the five custom-battle runs (the M73 lists, the four random-armies runs) change on purpose, the bot
attaching its leaders (the M73 lists in all 200 games, each random-armies run in 171), all clean. The M107 binary at the
defaults is the reference for every run.

M108 (D-110) adds actions (16.01). No shipped scenario, stock list or random army has one, and the bot performs none,
so all thirteen runs are identical to the M107 binary in every field (2,600 of 2,600 games, all clean). The M108 binary
is the reference for every run.

M109 (D-111) adds rules that secure objectives (14.03). No shipped scenario, stock list or random army has one, so
nothing is ever secured and all thirteen runs are identical to the M108 binary in every field (2,600 of 2,600 games, all
clean). The M109 binary is the reference for every run.

M110 (D-112) adds strategic reserves (20) with Deep Strike and Rapid Ingress. No shipped scenario, stock list or random
army places a unit in reserves (the `reserves` key that would is off), so all thirteen runs are identical to the M109
binary in every field (2,600 of 2,600 games, all clean). The M110 binary is the reference for every run.

M111 (D-113) adds transports (18) with Firing Deck (24.14). No shipped scenario, stock list, faction or random army has a
TRANSPORT (none of `data/units/` is one), so all thirteen runs are identical to the M110 binary in every field (2,600
of 2,600 games, all clean). The M111 binary is the reference for every run.

## Deployment and the summary

- The deployment step only exists in a scenario with `"deployment": "alternating"` (D-081). The bot sets up by M77's
  heuristic; M74's policy (Auto-place's spots in id order) answers when the heuristic has none.
- For a mission scenario (D-084, M86) the summary adds:
  - the games decided on VP and on points destroyed (equal VP), and the draws;
  - the mean objective VP, kill VP and points destroyed per side by the end.
- The summary has three teamwork lines per game and side (M78): gang-ups (an enemy unit engaged by two or more of ours
  at a Fight phase's start) and lone engagements; shooting spread (distinct targets per Shoot, the top target's share of
  a phase's selections); contact (units never within 12" of an enemy unit, first engagement round). The `--per-game`
  line is unchanged.
- M87 (D-086) adds, for a mission scenario, each area's mean VP per side, and for every scenario the largest melee: at
  each Fight phase's start, the most units (both sides) in one connected group of engagements, as a count and as a share
  of the units on the battlefield (each game's maximum, averaged).
- M88 (D-087–D-089) adds, on a battlefield with terrain, the `terrain (M88)` line, by the shooting side:
  - the ranged weapon selections whose target had the benefit of cover (13.08), as a count and a share;
  - per game, the enemy units within a shooting unit's longest range that none of its models could see because they
    were hidden (13.09), or because of obscuring areas or dense walls (13.10 / 13.11), counted before each Shoot.

  The `--per-game` line is unchanged.
- M89 (D-090) adds, on a battlefield with terrain, the `cover (M89)` line: the same counts as the `terrain (M88)` line
  read by the target's side (the enemy's ranged weapon selections into each side's units that had cover, and each
  side's units refused to an enemy shooter for Hidden or for terrain, per game). The `--per-game` line is unchanged.
- M90 (D-091) adds, for a mission scenario, `objective consolidations a game (M90): A x, B y`: the Objective
  Consolidations (12.08) committed per game and side. The `--per-game` line is unchanged.
- M91 (D-092) adds, for a mission scenario, `charges onto an objective a game (M91)` (committed charge moves with a model
  within range of an area), and with terrain `holds of fire a game (M91)` (units able to shoot, every model hidden, when
  the bot ended a Shoot step). The `--per-game` line is unchanged.

M112 (D-114) adds a step for each Epic Challenge window (just after a CHARACTER unit is selected to fight with an enemy
CHARACTER within 5" and a CP to spend) declined by the session for a bot whose `epic_challenge` key is 0; no shipped
scenario or random army has a SMOKE unit, so Smokescreen's window never opens there. The proof: all thirteen runs, 200
games each (2,600 games), at the defaults are identical to the M111 binary in every field but `steps` and `actions`
(every `state` and `trace` the same, all clean); V1, both bot scenarios and Strike (no CHARACTER) identical in every
field; 139 games gained 315 steps (rosters 5, objectives 1, terrain 8 and 5, random armies 22, 23, 26 and 31, the M73
lists 18), none fewer. The M112 binary is the reference for every run.

M113 (D-115) asks two new decisions only of a FLYING unit and of a unit with a surge rule; no shipped datasheet,
scenario, stock list or random army has either, so nothing changes there. The proof: all thirteen runs, 200 games each
(2,600 games), at the defaults are identical to the M112 binary in every field, all clean. The M113 binary is the
reference for every run.

M114 (D-116) changes play only for an AIRCRAFT unit (23.01-23.04: in reserves with the army, only an ingress move, back
in reserves at the end of the opponent's turn, passed by every move, ignored by some selections, charges and melee with
FLYING units only) and the battle-shock step's units in strategic reserves (only a repositioned unit can need a roll);
no shipped datasheet, scenario, stock list or random army has an AIRCRAFT unit, so nothing changes there. The proof:
all thirteen runs, 200 games each (2,600 games), at the defaults are identical to the M113 binary in every field, all
clean. The M114 binary is the reference for every run.

M115 (D-117) changes play only for a model without a base (`Base::hull`) and a Super-Heavy Walker unit; no shipped
datasheet, scenario, stock list or random army has either. The proof: all thirteen runs, 200 games each (2,600 games), at
the defaults are identical to the M114 binary in every field, all clean. The M115 binary is the reference for every run.

M116 (D-118) adds `--battle-size`; every identity run is at Incursion. The proof: all thirteen runs, 200 games each
(2,600 games), at the defaults are identical to the M115 binary in every field, all clean. The M116 binary is the
reference for every run. The decision times at Strike Force (D-118 part 6): random armies p95 12.0 ms (Incursion 6.7 ms),
the stock lists p95 44.5 ms (11.8 ms), within M44's 500 ms; the slowest single decision 7.7 s (a Havocs move plan).

M117 (D-119) applies the app's 24.39 Damaged (-1 to a damaged model's hit rolls); no shipped datasheet, scenario, stock
list or random army has it (the Tyrannofex's own "Damaged: 1-5 Wounds Remaining" is its datasheet's ability). The proof:
all thirteen runs, 200 games each (2,600 games), at the defaults are identical to the M116 binary in every field, all
clean. The M117 binary is the reference for every run.

M119 (D-121) adds the mission state (tags, operation markers, the turn history), kept only by a mission with
`"mission_state": true`; no shipped scenario, stock list or random army has one, and the bot's state hash leaves it out.
The proof: all thirteen runs, 200 games each (2,600 games), at the defaults are identical to the M118 binary in every
field, all clean. The M119 fixture (`tests/data/scenarios/m119_mission_state_44x60.json`): 50 games, all finished and
clean. The M119 binary is the reference for every run.

M120-M134 (D-122-D-136, the rest of Phase 2, one run) change play only in mission-pack games and under a mission with
cards, which no run of the set has. The proof, at the end of the run: all thirteen runs, 200 games each (2,600 games),
at the defaults are identical to the M119 binary in every field, all clean. From M134 the set adds the matrix
(`--matrix 1 --games 75`: every pairing of force dispositions on each of its layouts, the stock Incursion lists): 75 of
75 finished and clean with the M134 binary, the reference for every run.

M135 (D-137) moves the eleven datasheets into their catalogues' folders (byte for byte the same files; old flat paths
read through an alias table) and adds every other faction's datasheets, which no run draws from (the random armies keep
the ten of `data/factions.json`). The proof: all thirteen runs, 200 games each (2,600 games), at the defaults are
identical to the M134 binary in every field, all clean; the matrix 75 of 75 finished and clean. The M135 binary is the
reference for every run.

M136 (D-138) fills the fetch tool's gaps: every other faction's datasheets change, and of the eleven only the Chaos Lord
and the Chaos Terminator Squad gain a display-only `"entry_abilities"` block the loader ignores; Hunter profiles
(`WeaponProfile::hunter`) are on none of the ten the runs draw from. The proof: all thirteen runs, 200 games each (2,600
games), at the defaults are identical to the M135 binary in every field, all clean; the matrix 75 of 75 identical,
finished and clean. The M136 binary is the reference for every run.

M137 (D-139) adds the roster data to the catalogue files and a transport block to 81 datasheets, none of which the runs
draw from (the eleven are byte for byte the same); no code the arena runs changed. The proof: all thirteen runs, 200
games each (2,600 games), at the defaults identical to the M136 binary in every field, all clean; the matrix 75 of 75
identical, finished and clean.

M138 (D-140) adds the catalogue reader and its queries (`core/data/catalogue.hpp`), which nothing the arena runs reads,
and `Datasheet::transport_text`, which none of the datasheets the runs draw from has. The proof: all thirteen runs, 200
games each (2,600 games), at the defaults identical to the M137 binary in every field, all clean; the matrix 75 of 75
identical, finished and clean.

M139 (D-141) moves the four stock lists to format 2 (a roster: detachments, a Warlord, a disposition) and checks a
roster by 25; a format-2 list's Warlord model has the WARLORD keyword, which nothing reads. The thirteen runs draw from
no stock list, and the matrix plays the stock lists without their rosters (every pairing of dispositions, which no single
roster gives). The proof: all thirteen runs, 200 games each (2,600 games), at the defaults identical to the M137
binary's (the M138 reference) in every field, all clean; the matrix 75 of 75 identical, finished and clean. The stock
format-2 lists themselves (`--army-a data/armies/chaos_space_marines_incursion.json --army-b
data/armies/tyranids_incursion.json`, 10 games, and the same on `--mission-pack take_and_hold,take_and_hold`, 4 games)
play clean.

M140 (D-142) makes the builder's faction index and roster editing (`core/data/faction_index.hpp`, the client logic),
which nothing the arena runs reads; `data/factions.json`, the stock lists and the random armies are unchanged. The proof:
all thirteen runs, 200 games each (2,600 games), at the defaults identical to the M139 binary in every field, all clean;
the matrix 75 of 75 identical, finished and clean.

M141 (D-143) imports roster exports (`core/data/roster_*.hpp`, `client_2d/logic/roster_file.hpp`), which no run reads,
and makes the bot's Command Re-roll price of a random A count three or more dice (a Gorkanaut's 3D6 threw before; one
or two dice are priced as before). The proof: all thirteen runs, 200 games each (2,600 games), at the defaults identical
to the M140 binary in every field, all clean; the matrix 75 of 75 identical, finished and clean. Imported rosters play
clean: `--army-a tests/data/rosters/m141_legal_strike_force.rosz --army-b data/armies/tyranids_strike_force.json
--battle-size strike_force` (4 games) and `--army-a tests/data/rosters/m141_orks_incursion.rosz --army-b
data/armies/tyranids_incursion.json --mission-pack take_and_hold,take_and_hold` (2 games).

M142 (D-144) adds random format-2 rosters of any faction (`core/data/random_roster.hpp`), the arena's `--faction-a` /
`--faction-b`, `--mission-pack roster` and `--soak 1`, none of which a run of the set uses; D-079's random army is
unchanged (its generator and random unit moved to `core/data/random_unit.hpp` as they were), and `build_game_state`'s
check of unreadable core abilities became a function of its own with the same text. The proof: all thirteen runs, 200
games each (2,600 games), at the defaults identical to the M141 binary in every field, all clean; the matrix 75 of 75
identical, finished and clean. The soak (`--soak 1 --games 3`, Strike Force): 33 factions drawn and clean, 99 of 99 house and 99 of 99
pack games clean; Adeptus Custodes not drawn (Phase 4) and the two Titanicus catalogues not musterable (D-144).

The M142 follow-up (D-144 follow-up) reads Feel No Pain with a condition (24.12: "against mortal wounds", "against psychic
attacks") and makes `army_problems` report `build_game_state`'s refusals; none of the datasheets the runs draw from has
a Feel No Pain or an unreadable core ability. The proof: all thirteen runs, 200 games each (2,600 games), and the matrix's
75 identical to the M142 binary in every field, all clean. The soak (`--soak 1 --games 3`, Strike Force) now draws Adeptus Custodes:
34 factions drawn and clean, 102 of 102 house and 102 of 102 pack games clean (D-144 follow-up).

M143 (D-145) adds the swap-in tool (`tools/fetch_bsdata.py --swap`), which keeps what the set's scenarios, lists and
random armies name at the old pin through frozen copies, and the arena's `--root`; no run's data changes (no real swap).
The proof: all thirteen runs, 200 games each (2,600 games), and the matrix's 75 identical to the M142 follow-up binary
in every field, all clean. On a copy swapped to a synthetic catalogue set (D-145), every run with `--root` from the copy
(25 games each, 350 games) is identical to the same games at the repo: after a swap the set holds.

M144 (D-146) musters the two Titanicus catalogues (Towering Example), applies the corrections over BSData, checks Devoted
of Ynnead's Warlord by datasheet ids, flags BSData's unknown category limits as "legality unverified" (a note, never a
problem: the soak's rows and the arena's `--army-a` / `--army-b` print it), and makes the deployment scan on a map try an
all-oval unit turned along the edge when the first pass finds no spot. None of the set's datasheets, lists or scenarios
changes. The proof: all thirteen runs, 200 games each (2,600 games), and the matrix's 75 identical to the M143 binary in
every field, all clean. The soak (`--soak 1 --games 3`, Strike Force): 36 factions in 108 rows, every row drawn and
clean, house 108 of 108 and pack 108 of 108 games clean; both Titanicus catalogues drawn (a Warhound Warlord, Take and
Hold); 51 rosters with legality unverified.

## The army-rules identity set (M154, D-156)

M154 (D-156) makes the bot play army rules; with army rules off every run above plays byte for byte as before (the
fourteen runs at 40 games each, the matrix 15, identical in every field to the reference binary's first games). With
army rules on its play is new, so these runs are the reference later bot changes diff against (Release, the M154
defaults, `--per-game 1`; the stock lists are `data/armies/chaos_space_marines_incursion.json` for A and
`data/armies/tyranids_incursion.json` for B). Each line: games, winners, rejected + reverted + fallbacks, the decision
times and the SHA-256 (first 16 hex digits) of the run's `game` lines in order.

| Run | Flags | Result |
|---|---|---|
| ar_stockA | `--army-a <CSM> --army-b <Tyranids> --army-rules 1 --first A --games 200` | 200 finished, A 38 B 162, 0; p95 27.6 ms, max 723 ms; `ecd7106fe28ab4dc` |
| ar_stockB | `--army-a <CSM> --army-b <Tyranids> --army-rules 1 --first B --games 200` | 200 finished, A 43 B 157, 0; p95 27.0 ms, max 1145 ms; `9e978a051f89e93d` |
| ar_random_auto | `--random-armies 1 --army-rules 1 --games 200` | 200 finished, A 49 B 151, 0; p95 9.5 ms, max 540 ms; `b171f00bc47b4b20` |
| ar_random_hand | `--random-armies 1 --army-rules 1 --deploy hand --games 200` | 200 finished, A 41 B 159, 0; p95 9.8 ms, max 1075 ms; `71e4313877cb1a55` |
| ar_random_terrain_auto | `--random-armies 1 --army-rules 1 --terrain data/scenarios/incursion_terrain_44x60.json --games 200` | 200 finished, A 47 B 153, 0; p95 13.9 ms, max 383 ms; `b96477115cb7ae79` |
| ar_random_terrain_hand | the same with `--deploy hand` | 200 finished, A 35 B 165, 0; p95 13.9 ms, max 492 ms; `2966559a413166b5` |
| ar_matrix | `--matrix 1 --army-rules 1 --games 75` | 75 finished, A 14 B 60, 1 draw, 0; p95 24.4 ms, max 692 ms; `a2d1b32126821f92` (re-recorded by M157, below) |

The M73 lists are format 1 and carry no roster, so they are left out (the stock lists stand for them). The decision
times at 2,000 points with army rules on (the Strike Force stock lists, `--battle-size strike_force --army-rules 1`) are
in D-156 section 6. With the five M154 keys 0 (`--weights army_rule_odds=0,rule_uses=0,faction_stratagems=0,
stratagem_discounts=0,rule_choices=0`) the bot plays as before M154 with army rules on (D-156: the stock lists' games
checked identical to a pre-M154 binary's).

M156 (D-162) changes play at the defaults on purpose (`purpose` 0.2 and `aggression` 0.5), and every `--per-game` line
now ends with the idle unit-turns (" idle a/b"). The proof that nothing else changed: the thirteen runs of the identity
set (V1, both bot scenarios, Strike, the rosters, the objective scenario, the terrain scenario with `--first A` and
`--first B`, random armies auto and hand, with and without `--terrain`, the M73 lists), 40 games each, with `--weights
purpose=0,aggression=0` identical, line for line, to the M155 binary built with M156's arena counter (520 of 520 games).
Compare a line from a binary older than M156 without the idle field. From M156 on the reference for every run is the
M156 binary at the defaults; the army-rules references above predate it.

M157 (D-163) keeps each stock list's roster on the matrix with army rules on (`ai::pack_stock_list`: its army faction,
detachments, Warlord and enhancements; the pairing's force disposition overrides the roster's), so the detachment rules
and enhancements play there. The proof that nothing else changed: the thirteen runs at 40 games, the matrix at 75 (army
rules off) and the six other army-rules runs above at 40, identical, line for line, to the M156 binary (835 of 835
games). `ar_matrix` is re-recorded (the M157 binary, Release, the defaults, `--per-game 1`; the hash is `grep '^game' |
sha256sum`'s first 16 hex digits): 75 finished, A 13 B 61, 1 draw, 0; p95 56.4 ms, max 1343 ms; `d15d3a672a7290bd`
(the M156 binary, without the rosters: A 18 B 57, p95 35.5 ms, `f3fbc9d091bf75d4`). From M157 on the M157 binary is the
reference for `ar_matrix`; the M156 binary stays the reference for the rest.

M158 (D-164) adds conditions, subjects and durations to the record format; no stock record uses them, so play is
unchanged. The proof: the thirteen runs at 40 games and the matrix at 75 (army rules off) identical, line for line, to
the M157 binary (595 of 595 games), and `ar_matrix` (75) too. The six other army-rules runs at 40 play identically
(every game's `actions` and `trace`), but the `state` hash differs in the games a wipe-out ended in the middle of a
phase (77 of 240): the new `UnitPhaseFlags::targeted` is recorded with records in play and is cleared only when
the phase ends. Compare those runs without the `state` field (`sed 's/ state [0-9a-f]*//'`) against a binary older
than M158.

M159 (D-165) adds triggers and their steps to the record format; no stock record uses them, so play is unchanged. The
proof: the thirteen runs at 40 games and the matrix at 75 (army rules off) identical, line for line, to the M158 binary
(595 of 595 games), and the seven army-rules runs (315 games) identical too, the `state` hash included.

M160 (D-166) and M161 (D-167) add reserves, set-up and moves, then grants, stratagems and objectives, to the record
format; no stock record uses them, so play is unchanged. M161's proof: the thirteen runs at 40 games and the matrix at 75
(army rules off) identical, line for line, to the M160 binary (595 of 595 games), and the seven army-rules runs (315
games) identical too, the `state` hash included (`ar_matrix` still `d15d3a672a7290bd`).

M162 (D-168) writes the first records of batch 4.2 (the Marks of Chaos and six Chaos Space Marines detachments); the
stock lists use none of them, so play is unchanged. The proof: the thirteen runs at 40 games and the matrix at 75 (army
rules off) identical, line for line, to the M161 binary (595 of 595 games), and the seven army-rules runs (315 games)
identical too, the `state` hash included. Its bot fix (a rule's move with no model moved is left unmade where none
stands) reaches only rule moves: `v1` and `ar_stockA` re-run with the final binary are identical too.

M163 (D-169) writes eight more Chaos Space Marines detachments' records; the stock lists use none of them, so play is
unchanged. The proof: the thirteen runs at 40 games and the matrix at 75 (army rules off) identical, line for line, to
the M162 binary (595 of 595 games), and the seven army-rules runs (315 games) identical too, the `state` hash included
(`ar_matrix` still `d15d3a672a7290bd`). Its bot fix (the hazard and mortal-wound sums drop a record's Feel No Pain grant
from their scratch copy) reaches only units with such a grant, which none of the set's games had.

M164 (D-170) writes the Chaos Space Marines' datasheet abilities' records, sources four hull footprints (so the
Predators, the Land Raider, the Vindicator and the Noctilith Crown load) and gives three more datasheets list building;
the stock lists use none of them, so play is unchanged. The proof: the thirteen runs at 40 games and the matrix at 75
(army rules off) identical, line for line, to the M163 binary (595 of 595 games), and the seven army-rules runs (315
games) identical too, the `state` hash included (`ar_matrix` still `d15d3a672a7290bd`). Its one change to an existing
rule (a support unit leads its bodyguard unit too, 19.01) reaches only Master of Executions and Masters of the
Maelstrom, in no list of the set.

M165 (D-171) writes the Tyranids' detachments' records; the stock lists use none of them, so play is unchanged. The
proof: the thirteen runs at 40 games and the matrix at 75 (army rules off) identical, line for line, to the M164 binary
(595 of 595 games), and the seven army-rules runs (315 games) identical too, the `state` hash included (`ar_matrix`
still `d15d3a672a7290bd`). Its changes to existing forms (a triggered effect's cover, a stratagem's keyword for any
lifetime, a TARGET of one unit or up to N of a kind) reach only records the set's lists don't take.

M166 (D-172) and M167 (D-173) write the Tyranids' datasheet abilities and the allied units' rules in the Chaos Space
Marines catalogue; the set's lists and random armies take none of their datasheets. M167's proof: the thirteen runs at
40 games and the matrix at 75 (army rules off) identical, line for line, to the M166 binary (595 of 595 games), and the
seven army-rules runs (315 games) identical too, the `state` hash included (`ar_matrix` still `d15d3a672a7290bd`).

M168 (D-174) and M168b (D-175) write the long tail of both catalogues. M168b's proof: the thirteen runs at 40 games and
the matrix at 75 (army rules off) identical, line for line, to the M168 binary (595 of 595 games), and the seven
army-rules runs (315 games) identical too, the `state` hashes included: the set's lists and random armies take none of
the milestone's records, so no new decision is met. The measurement with army rules on, where they are: the stock Strike
Force lists (2 games with each side first) and random Chaos Space Marines against Tyranids rosters at Strike Force
(`--random-armies 1 --faction-a chaos_space_marines --faction-b tyranids --army-rules 1`, seeds 1-10 on the house
mission and 1-10 on the pack with `--mission-pack roster`) all finish with 0 rejected, 0 reverted and 0 fallbacks
(random rosters 4-6 and 3-7, against 4-6 and 2-8 for the M168 binary on the same seeds). Before the policy took the
rule decisions' preferred answer where the engine refuses the defaults' (D-175 section 7), the same games had 4
fallbacks, Guns Blazing's shooting aimed by the Shooting phase's plan at another unit; with it every game's `state` is
the same and the fallbacks are gone. Decision time: p95 465 and 365 ms (the M168 binary 494 and 399 ms), max 14.2 s and
24.2 s (11.5 s and 10.2 s); the slowest decisions in the pack games' traces are the movement planner's (a Normal move of
a large Tyranid unit, 25 s), not a rule's answer.

M169 (D-176) changes play with army rules on at its defaults on purpose (`chooser_turn`, `rule_positions` and
`stratagem_discounts` on). The proof that nothing else changed: the thirteen runs at 40 games and the matrix at 75
(army rules off) identical, line for line, to the M168b binary (595 of 595 games), and the seven army-rules runs with
`--weights chooser_turn=0,rule_positions=0,stratagem_discounts=0` identical too (315 of 315 games, the `state` hash
included). The seven army-rules runs are re-recorded at the M169 defaults (Release, `--per-game 1`; the hash is `grep
'^game' | sha256sum`'s first 16 hex digits); from M169 on the M169 binary is the reference for all seven, the M156
binary stays it for the rest:

| Run | Result at the M169 defaults |
|---|---|
| ar_stockA | 40 finished, A 1 B 39, 0; p95 92.3 ms, max 1321 ms; `d871962b013c006d` |
| ar_stockB | 40 finished, A 2 B 38, 0; p95 83.3 ms, max 1784 ms; `f8cd599752f7715e` |
| ar_random_auto | 40 finished, A 8 B 32, 0; p95 10.5 ms, max 418 ms; `b98659a7ac2d5ecb` |
| ar_random_hand | 40 finished, A 8 B 32, 0; p95 10.4 ms, max 629 ms; `234c989734321417` |
| ar_random_terrain_auto | 40 finished, A 13 B 27, 0; p95 15.3 ms, max 490 ms; `59bd3629aaafa096` |
| ar_random_terrain_hand | 40 finished, A 11 B 29, 0; p95 15.6 ms, max 399 ms; `ebea63e92ae89f6c` |
| ar_matrix | 75 finished, A 7 B 68, 0; p95 144.1 ms, max 3712 ms; `97bbc4d85989326c` |

Every stock-list and matrix game changes; 4-6 of the 40 random-army games a run change, with the same winners. To
compare a later binary with a binary older than M169, run it with the same three keys 0.
