# Replays: regenerating and checking them

Moved verbatim from `CLAUDE.md` in M84. `CLAUDE.md` keeps a pointer here; read this file when the task needs it.

## Regeneration commands

```bash
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/linux && (cd build/linux && ctest)
# Regenerate tests/replays/ on purpose only, then check the diff:
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=Replay.DISABLED_RegenerateReplays
# The bot-game replay m46_bot_fight_moves.json (20 Termagants, seed 1) comes from the ai tests instead (M46):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M46_Replay.DISABLED_RegenerateFightMoveReplay
# and m68_rosters_normal_bot_game.json (the rosters, seed 5) likewise (M68):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M68_Replay.DISABLED_RegenerateRostersNormalBotGameReplay
# and m73_custom_bot_game.json (two custom lists, seed 1) likewise (M73):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M73_Replay.DISABLED_RegenerateCustomBotGameReplay
# and m77_custom_hand_deploy_bot_game.json (custom lists set up by hand, seed 1) likewise (M77):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M77_Replay.DISABLED_RegenerateCustomHandDeployBotGameReplay
# and m88_terrain.json (the terrain scenario, seed 80: bot play with one scripted detour) likewise (M88):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M88_Replay.DISABLED_RegenerateTerrainReplay
# and m89_cover_bot_game.json (the terrain scenario, a whole bot game playing for cover) likewise (M89):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M89_Replay.DISABLED_RegenerateCoverBotGameReplay
# and m87_objectives_bot_game.json (the objective scenario, seed 29, a whole bot game playing the mission) (M87):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M87_Replay.DISABLED_RegenerateObjectivesBotGameReplay
# and m91_bot_game.json (the terrain scenario, seed 6, the bot with the five M91 features on) (M91):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M91_Replay.DISABLED_RegenerateM91BotGameReplay
# m94_paced_rolls.json (every kind of roll a step of its own, seed 1) comes from wh40k_tests (M94):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D095_Replay.DISABLED_RegenerateM94Replay
# and m95_stratagems.json (each stratagem used, and each window declined, a step of its own, seed 266) likewise (M95):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D096_Replay.DISABLED_RegenerateM95Replay
# and m96_reactions.json (Fire Overwatch, Heroic Intervention and Counteroffensive, seed 1) likewise (M96):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D097_Replay.DISABLED_RegenerateM96Replay
# and m97_stratagems.json (Explosives and Crushing Impact, seed 1) likewise (M97):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D099_Replay.DISABLED_RegenerateM97Replay
# and m99_critical_wounds.json ([ANTI], [DEVASTATING WOUNDS] and [MELTA] with the roster weapons, seed 7) likewise (M99):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D101_Replay.DISABLED_RegenerateM99Replay
# and m100_weapon_abilities.json ([LETHAL HITS: INFANTRY], [PSYCHIC] and [ONE SHOT] as stand-ins on V1, seed 1) (M100):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D102_Replay.DISABLED_RegenerateM100Replay
# and m101_indirect_precision.json (indirect shooting over a barricade area, then [PRECISION], seed 1) (M101):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D103_Replay.DISABLED_RegenerateM101Replay
# and m102_weapon_leftovers.json ([RAPID FIRE D3], [SUSTAINED HITS D3], a D3 melee A, 24.23's choice, seed 167) (M102):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D104_Replay.DISABLED_RegenerateM102Replay
# and m104_feel_no_pain_deadly_demise.json (Feel No Pain 5+ and Deadly Demise 1 as stand-ins on V1, seed 13) (M104):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D106_Replay.DISABLED_RegenerateM104Replay
# and m105_stealth_fights_first.json (Stealth and Fights First as stand-ins on V1's Termagants, seed 555) (M105):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D107_Replay.DISABLED_RegenerateM105Replay
# and m106_scouts_infiltrators.json (Infiltrators and scout moves as stand-ins on V1's armies set up by hand) (M106):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D108_Replay.DISABLED_RegenerateM106Replay
# and m107_attached_units.json (two attached units formed from a scenario; a volley at one, seed 107) (M107):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D109_Replay.DISABLED_RegenerateM107Replay
# and m108_actions.json (an action started at the Shoot step and completed at the end of the turn, seed 108) (M108):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D110_Replay.DISABLED_RegenerateM108Replay
# and m109_secure.json (South secured at the end of a Movement phase and held with nobody there, seed 109) (M109):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D111_Replay.DISABLED_RegenerateM109Replay
# and m110_reserves.json (two ingress moves, a Deep Strike and Rapid Ingress, seed 110) likewise (M110):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D112_Replay.DISABLED_RegenerateM110Replay
# and m111_transports.json (Firing Deck, then a Rapid Disembark after the transport's normal move, seed 111) (M111):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D113_Replay.DISABLED_RegenerateM111Replay
# and m112_epic_challenge_smokescreen.json (Epic Challenge on both CHARACTER units, then Smokescreen, seed 112) (M112):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D114_Replay.DISABLED_RegenerateM112Replay
# and m113_flying_surging.json (the stand-in jetbikes fly over a wall, then the Termagants' surge move, seed 113) (M113):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D115_Replay.DISABLED_RegenerateM113Replay
# and m114_aircraft.json (both stand-in fighters arrive, one shoots and goes back into reserves, seed 114) (M114):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D116_Replay.DISABLED_RegenerateM114Replay
# and m115_super_heavy_walker.json (the stand-in walker gains MOBILE and walks through a 6" wall, seed 115) (M115):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D117_Replay.DISABLED_RegenerateM115Replay
# and m116_strike_force.json (a Strike Force custom battle of the stock Strike Force lists, seed 116) (M116):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D118_Replay.DISABLED_RegenerateM116Replay
# and m117_phase_steps.json (battle round 1 of M109's fixture, every phase step, a damaged sergeant, seed 117) (M117):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D119_Replay.DISABLED_RegenerateM117Replay
# and m118_search_and_destroy.json (the rosters set up on the Search and Destroy deployment map, seed 118) (M118):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D120_Replay.DISABLED_RegenerateM118Replay
# and m119_mission_state.json (the V1 battle with mission state and two objectives, stationary shooting, seed 119) (M119):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D121_Replay.DISABLED_RegenerateM119Replay
# and m120_mission_actions.json (four card actions on M120's fixture and Sensor Sweep's marker, seed 120) (M120):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D122_Replay.DISABLED_RegenerateM120Replay
# and m121_scoring.json (two test cards scored on M121's fixture to Side A's round 2 Movement phase, seed 121) (M121):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D123_Replay.DISABLED_RegenerateM121Replay
# and m122_card_rules.json (four test cards' selections on M122's fixture from the start of the battle, seed 122) (M122):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D124_Replay.DISABLED_RegenerateM122Replay
# and m123_primaries.json (Immovable Object against Unstoppable Force on M123's fixture, seed 123) (M123):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D125_Replay.DISABLED_RegenerateM123Replay
# and m124_primaries.json (Search and Scour against Vanguard Operation on M124's fixture, seed 124) (M124):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D126_Replay.DISABLED_RegenerateM124Replay
# and m125_primaries.json (Extract Relic against Locate and Deny on M125's fixture, seed 125) (M125):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D127_Replay.DISABLED_RegenerateM125Replay
# and m126_mission_pack.json (the mission sequence's step 5 on M126's pack scenario, seed 126) (M126):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D128_Replay.DISABLED_RegenerateM126Replay
# and m127_secondaries.json (step 6 and Side A's first draws on M127's pack scenario, seed 127) (M127):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D129_Replay.DISABLED_RegenerateM127Replay
# and m128_secondaries.json (step 6 and Side A's first draws from the 18 cards on M128's pack scenario, seed 128) (M128):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D130_Replay.DISABLED_RegenerateM128Replay
# and m129_polygon.json (a mission-pack game on the M129 test layout, whose objectives are rectangles, seed 129) (M129):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D131_Replay.DISABLED_RegenerateM129Replay
# and m133_custom_mission_pack.json (a custom battle on the mission pack: the stock Strike Force lists, seed 133) (M133):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D135_Replay.DISABLED_RegenerateM133Replay
# and m134_mission_pack_bot_game.json (a whole bot game on the mission pack, with its fixture scenario, seed 134) (M134):
./build/linux/tests/ai/wh40k_ai_tests --gtest_also_run_disabled_tests --gtest_filter=M134_Replay.DISABLED_RegenerateM134Replay
# and m151_army_rules.json (army rules on: Hive Predators, Black Crusade and a shot at the Termagants, seed 151) (M151):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D153_Replay.DISABLED_RegenerateM151Replay
# and m162_marks_of_chaos.json (army rules on: Pactbound Zealots, a CHAOS UNDIVIDED unit's Profane Zeal, seed 162) (M162):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D168_Replay.DISABLED_RegenerateM162Replay
# and m163_chaos_cult.json (army rules on: Chaos Cult, a Desperate Pact) (M163):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D169_Replay.DISABLED_RegenerateM163Replay
# and m164_unholy_bloodshed.json (army rules on: Possessed, a Dark Pact then Unholy Bloodshed, seed 164) (M164):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D170_Replay.DISABLED_RegenerateM164Replay
# and m165_swarming_masses.json (army rules on: Unending Swarm, Swarming Masses before fifteen Termagants shoot, seed 165) (M165):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D171_Replay.DISABLED_RegenerateM165Replay
# and m166_harpooned.json (army rules on: a Norn Assimilator's harpooned charge) (M166):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D172_Replay.DISABLED_RegenerateM166Replay
# and m167_searing_flames.json (army rules on: an allied unit's Searing Flames) (M167):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D173_Replay.DISABLED_RegenerateM167Replay
# and m168_malign_sacrifice.json (army rules on: a Dark Apostle's Malign Sacrifice, seed 168) (M168):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D174_Replay.DISABLED_RegenerateM168Replay
# and m168b_seed_spore_mines.json (army rules on: Biovores' Seed Spore Mines, seed 1682) (M168b):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D175_Replay.DISABLED_RegenerateM168bReplay
# and m181_devout_push.json (army rules on: DEVOUT PUSH, then a pile-in move of a rolled D3+3", seed 181) (M181):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D198_Replay.DISABLED_RegenerateM181Replay
# and m181b_primarch.json (army rules on: Primarch of the First Legion's choice of two, then Mist-wreathed Shadow Realms
# and the Lion's ingress move in battle round 1, seed 1812) (M181b):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D199_Replay.DISABLED_RegenerateM181bReplay
# and m207_orders.json (army rules on: a Castellan's Take Aim! issued to Cadian Shock Troops, who then shoot, seed 207)
# (M207):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D237_Replay.DISABLED_RegenerateM207Replay
# and m208_hasty_extraction.json (army rules on: a charge target embarks by HASTY EXTRACTION, seed 211) (M208):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D238_Replay.DISABLED_RegenerateM208Replay
# and m209_tremor_quake.json (army rules on: battle-shock tests as the tremor cannon selects its target, seed 209) (M209):
./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D239_Replay.DISABLED_RegenerateM209Replay
# M96's check that a format change adds only declines: the old files (git show HEAD:) in a directory, each new file
# must be its old file converted by with_roll_steps:
WH40K_FORMAT3_DIR=<dir> ./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D097_Replays.DISABLED_CompareWithFormat3Files
# M97's check, the same for format 4 -> 5 (the old files in a directory; it also counts the declines added):
WH40K_FORMAT4_DIR=<dir> ./build/linux/tests/wh40k_tests --gtest_also_run_disabled_tests --gtest_filter=D099_Replays.DISABLED_CompareWithFormat4Files
```
(The M73 and M77 tests also rewrite their fixture scenario under `tests/data/scenarios/`. M75's builder-battle scenario
is rewritten by `M75_Builder.DISABLED_RegenerateBuilderBattleScenario`.)

Every bot game is the bot (Normal) on both sides (D-085, M85: one bot). The Easy and Hard games m45, m47, m58, m70 and
m75 went with those levels; they are in git under the tag `bots-three-levels`.

On Windows the same two tests are `build/default/tests/Debug/wh40k_tests.exe` and
`build/default/tests/ai/Debug/wh40k_ai_tests.exe` with the same flags.

## Rules for saved replays

- Replays are regenerated only on purpose (`Replay.DISABLED_RegenerateReplays`, and `M46_Replay.DISABLED_RegenerateFightMoveReplay` / `M68_Replay.DISABLED_RegenerateRostersNormalBotGameReplay` / `M73_Replay.DISABLED_RegenerateCustomBotGameReplay` / `M77_Replay.DISABLED_RegenerateCustomHandDeployBotGameReplay` in the ai tests for `m46_bot_fight_moves.json` / `m68_rosters_normal_bot_game.json` / `m73_custom_bot_game.json` / `m77_custom_hand_deploy_bot_game.json`; see Build and test). Existing replay files must come out byte-identical; check with `git diff tests/replays`. The `TheSavedFileMatchesTheGame` tests check that the bot files are what the bot plays now:
  - `M68_Replay`: `m68_rosters_normal_bot_game.json` is what the bot plays.
  - `M73_Replay`: `m73_custom_bot_game.json` is what the bot plays on two custom lists.
  - `M77_Replay`: `m77_custom_hand_deploy_bot_game.json` is what the bot plays, its deployment by hand included.
  - The Teamwork batch (M80–M83, D-083) regenerated m68, m73 and m77 on purpose; m46 stayed byte-identical. (The tests
    that played the pre-batch games with `Generation::M77` went with the switch at M85, D-085.)
- M88: `m88_terrain.json` is bot play on the terrain scenario from battle round 1 with one scripted move (a MONSTER's
  two straight lines round a dense wall, 13.06; the bot itself detours from M89). It is checked by the engine replay
  only (`M88_Replay` in `wh40k_tests` checks its cover, its detour and its hidden target with core alone), with no
  `TheSavedFileMatchesTheGame` test, so bot changes leave it valid. Regenerate it only if the engine's terrain rules
  change. Since M89 (D-090) its generator plays the bot at `cover` 0 (the M88 bot), so regenerating it gives the same
  file.
- M89: `m89_cover_bot_game.json` is a whole bot game on the terrain scenario, the bot playing for cover (D-090): shots
  into cover, a hidden unit refused to a shooter, and the bot's own two-leg moves round a wall. `M89_Replay` replays it
  with core alone, and its `TheSavedFileMatchesTheGame` checks that it is what the bot plays now.
- M90 (D-091): `m90_objective_consolidation.json` is scripted by `Replay.DISABLED_RegenerateReplays` from an embedded
  initial state built from the objective scenario (seed 1): the Chaos Terminators destroy two Termagants south of the
  Centre and make an Objective Consolidation onto it (12.08). `D091_Replay` checks it and that the file is what the
  builder plays now. M90 regenerated `m87_objectives_bot_game.json` on purpose: Objective Consolidation gives Side B a
  Consolidate decision at step 550 (6 added lines, the same seed and checks); every other replay stayed byte-identical.
- M91 (D-092): `m91_bot_game.json` is a whole bot game on the terrain scenario (seed 6) with the five M91 features
  switched on (they default to 0): charges onto an objective and an Objective Consolidation. `M91_Replay` replays it with
  core alone, and its `TheSavedFileMatchesTheGame` checks it is what the bot with those weights plays now. The m87 and
  m89 generators are pinned to the five keys at 0, and every older replay stayed byte-identical.
- M92 (D-093): `m92_retarget.json` is scripted by `Replay.DISABLED_RegenerateReplays` (seed 2, picked by
  `Replay.DISABLED_SearchM92Seed`) from an embedded V1 state with a second Termagant unit: Focused Fire's target is
  destroyed by the first batch and the attacker gives it the other unit (04.03.03). `D093_Replay` checks it. Every older
  replay stayed byte-identical.
- M93 (D-094): the objective scenario's objectives became 14.01.01 markers, so two replays were regenerated on purpose:
  `m87_objectives_bot_game.json` (the same seed and checks, the game played over the markers) and
  `m90_objective_consolidation.json` (its setup 5" further north, so the Terminators start within range of the Centre
  marker and consolidate staying within range; for a marker "within 3" of the objective" is being within range). Every
  other replay stayed byte-identical; the terrain scenario's bot games did not change (`gone_to_ground` defaults to 0).
- M94 (D-095): **format 2.** Every dice roll is a `RollDice` decision of its roller's, and a format-2 replay records
  each one as a step (`run_replay` plays it paced: `start_game_paced`, `apply_action_paced`); format 1 (every roll made
  inside the step that leads to it) still runs inline. All 28 replays were regenerated on purpose as format 2, with
  their description, initial state and `expect` block unchanged and the same steps once the 1009 roll steps are taken
  out (a script checked each file against `git show HEAD:`). The core builders still script the players' choices with
  the rolls inline; `save_if_clean` writes them through `with_roll_steps`, and the "the file is what the builder plays
  now" checks and every `TheSavedFileMatchesTheGame` compare both sides as format 2. Code that re-applies a file's
  steps follows its format (`M88_Replay`). `m94_paced_rolls.json` (`D095_Replay`) answers every kind of roll, a
  Desperate Escape's hazard and battle-shock rolls among them, and is checked against the same game played inline.
  `tests/data/legacy/` keeps `m8_shooting` and `m62_random_characteristics` as M93 wrote them (format 1) and an M93
  save: `D095_Replays` and `M94_Saves` load them. `M94_Legacy` checks the save byte for byte against the same game's
  save now with its roll steps taken out (its generator writes that, so re-running it rewrites the same file). `D095_Closure.DISABLED_DumpReplayEvents` (with
  `WH40K_EVENT_DUMP_DIR`) writes every replay's events and final state: the M93 and M94 dumps were byte-identical.
- M95 (D-096): **format 3.** A reaction window is a `UseStratagems` decision, and a format-3 replay records each answer as
  a step (`DeclineStratagems` or `UseStratagem`). A random D is rolled per attack that inflicts damage (D-069), each roll
  a `RollDice{Damage}` step of its own. All 29 replays were regenerated on purpose as format 3. A script checked each
  file against `git show HEAD:`: the same initial state and `expect` block, and the same steps once the `RollDice` and
  `DeclineStratagems` steps are taken out. The files gained 958 decline steps and 8 damage rolls, and no other roll.
  Only `m94_paced_rolls.json`'s description changed: its damage rolls are "one per attack since M95", and it has one.
  Formats 1 and 2 still load:
  - `run_replay`, `with_roll_steps`, `Timeline` and `GameSession::from_save_json` convert them.
  - Format 1 has every roll made and every window declined, each as a step.
  - Format 2 is converted step by step:
    - a window before a recorded step is declined;
    - after a recorded damage roll, the batch's further damage rolls are made;
    - windows at the end are declined, but a pending roll is left waiting.
  - `tests/data/legacy/` adds format-2 copies of `m8_shooting` and `m62_random_characteristics` and two M94 saves
    (`*_format2.json`). `D095_Replays` and `M94_Saves` check that they turn into the current files.

  `m95_stratagems.json` (`D096_Replay`, seed 266) uses each stratagem once:
  - Side A re-rolls a missed hit and, as the defender, a failed save.
  - Side B's Insane Bravery passes a battle-shock roll.
  - Side B re-rolls a damage roll of 1 and a charge roll that had no target, which then reaches its target.

  `D095_Closure.EverySavedReplayPlaysTheSamePacedAndInline` checks it paced only: inline play declines every window,
  so a game that uses a stratagem has no inline twin. The bot plays Command Re-roll by default since M95 (D-096). The
  bot-game generators (m46, m68, m73, m77, m87, m88, m89, m91) play the bot without stratagems
  (`tests/ai/bot_configs.hpp`), so their files and `TheSavedFileMatchesTheGame` checks stayed as they were. The M94 and M95 `DISABLED_DumpReplayEvents` dumps, with
  `WH40K_EVENT_DUMP_WITHOUT=DamageRolled`, are byte-identical for all 29 older replays.
- M96 (D-097): **format 4.** The windows that follow no roll (15.08 Fire Overwatch and 15.11 Heroic Intervention at the
  end of the opponent's Movement and Charge phases, 15.12 Counteroffensive just after an enemy unit has fought) are
  `UseStratagems` decisions too, and a format-4 replay records each answer, with what it leads to (a snap shot's
  `Shoot`, a heroic charge's roll and move). All 30 replays were regenerated on purpose as format 4.
  `D097_Replays.DISABLED_CompareWithFormat3Files` checked each against its format-3 file (`git show HEAD:`): every new
  file is exactly the old one converted by `with_roll_steps` (the same description, initial state and `expect`, and
  only the new windows' declines added: 129 of them). Formats 1 to 3 still load:
  - `run_replay`, `with_roll_steps`, `Timeline` and `GameSession::from_save_json` convert them;
  - format 3 is converted by declining every new window before each recorded step and at the end
    (`with_roll_steps_from_format3`); formats 1 and 2 as before (every window declined).
  - `tests/data/legacy/` adds format-3 copies of `m8_shooting` and `m62_random_characteristics` (`D095_Replays` turns
    each into the current file) and three M95 saves (`M96_Saves`: the same game played now, a save still waiting at its
    Command Re-roll window, and a save after a Movement phase that gains Side B's declined Fire Overwatch window).

  `m96_reactions.json` (`D097_Replay`, seed 1, picked by `D097_Replay.DISABLED_SearchM96Seed`): the V1 scenario with
  the Termagants 4.9" north of the Intercessors and a one-Termagant unit beside them; Side B starts with 4 CP.
  - At the end of Side A's Movement phase Side B uses Fire Overwatch: the Termagants snap shoot, and a 6 hits.
  - The Intercessors charge; at the end of the Charge phase Side B uses Heroic Intervention, Into the Fray: the lone
    Termagant's roll above 6 becomes 6, and it charges.
  - In the Fight step Side B uses Counteroffensive on the Termagants after the Intercessors fight: they fight next,
    before the lone Termagant (Fights First from its charge).

  The bot plays Fire Overwatch by default since M96; the bot-game generators still play the bot without stratagems
  (`without_stratagems()` turns the new keys off too), so their files changed only by the new windows' declines.
  `D095_Closure.EverySavedReplayPlaysTheSamePacedAndInline` checks the two stratagem replays paced only. The M95 and M96
  `DISABLED_DumpReplayEvents` dumps of the 30 older replays are byte-identical with no filter: a game without the new
  stratagems gains no event, and 14.02.01's move (objective control on entering the End of Phase step) changes no
  event's order.
- M97 (D-099): **format 5.** The window just after a charge move (15.06 Crushing Impact, `WindowTiming::AfterChargeMove`)
  is a `UseStratagems` decision too, and a format-5 replay records each answer, with what it leads to (the selection,
  `SelectModelAndEnemy`; the roll, `RollDice{CrushingImpact}`; the casualties). 15.05 Explosives answers the Shoot
  decision (`UseStratagem` beside the Shoot templates), so it needed no format change of its own. All 31 replays were
  regenerated on purpose as format 5. `D099_Replays.DISABLED_CompareWithFormat4Files` checked each against its format-4
  file (`git show HEAD:`): every new file is exactly the old one converted by `with_roll_steps` (the same description,
  initial state and `expect`), with only declines added: 11 of them, in the 8 replays where a MONSTER ends a charge move
  in its own Charge phase with CP to spend (m60, m61, m63, m65, m68, m73, m87, m91). Formats 1 to 4 still load:
  - `run_replay`, `with_roll_steps`, `Timeline` and `GameSession::from_save_json` convert them;
  - format 4 is converted by declining every AfterChargeMove window before each recorded step and at the end
    (`with_roll_steps_from_format4`); format 3 declines those and D-097's; formats 1 and 2 as before.
  - `tests/data/legacy/` adds the M96 files `m8_shooting_format4.json`, `m62_random_characteristics_format4.json` (their
    games have no such window: `D095_Replays` turns each into the current file),
    `m60_hazard_and_extra_attacks_format4.json` (its Hive Tyrant's charge gains a decline: `D099_Replays`) and an M96
    save after the Tyrant's charge, `m96_save_monster_charge_format4.json` (`M97_Saves`: it loads with the window
    declined, the same game played now).

  `m97_stratagems.json` (`D099_Replay`, seed 1, picked by `D099_Replay.DISABLED_SearchM97Seed`): the monsters fixture
  (D-073) with Side A first.
  - Side A's Shoot step: Explosives on the Legionaries (GRENADES), one of them and the Hive Tyrant 2.04" away selected;
    six D6, each 4+ a mortal wound on the Tyrant; then the Legionaries shoot at it (Explosives doesn't select a unit to
    shoot).
  - Side B's Charge step: the Hive Tyrant charges the Legionaries and Side B uses Crushing Impact just after the charge
    move: ten D6 (its T), each 5+ a mortal wound on the Legionaries (Side A's casualty order), then each 1 one on the
    Tyrant (Side B's). The replay stops at the Pile In step.

  The bot plays neither stratagem by default (its keys are 0 until measured, D-099); the bot-game generators play
  without stratagems anyway (`without_stratagems()` turns the new keys off too), so their files changed only by the
  new windows' declines. `D095_Closure.EverySavedReplayPlaysTheSamePacedAndInline` checks the three stratagem replays
  paced only. The M96 and M97 `DISABLED_DumpReplayEvents` dumps of the 31 older replays are byte-identical with no
  filter: declining a window emits nothing.
- M103 (D-105): the regenerated `data/units/` changed four datasheets' ability names (the X of Deadly Demise and Scouts,
  the Genestealers' hidden Stealth left out). `m90_objective_consolidation.json`, `m97_stratagems.json` and
  `m99_critical_wounds.json` embed an initial state built from those files and check that the file is what the builder
  plays now, so they were regenerated on purpose: a script checked each against `git show HEAD:`, identical once each
  embedded unit's `abilities` is removed. The seven other embedded-state replays built from the same datasheets (m59,
  m60, m61, m62, m63, m65, m72) have no such check and were kept byte for byte as older files; regenerating them changes
  only those names. Every replay that names a scenario stayed byte-identical. `D105_Serialization` checks that every
  replay file loads and saves byte for byte.
- M104 (D-106): 24.08 Deadly Demise is resolved, so every game in which a Hive Tyrant, Screamer-killer or Tyrannofex
  is destroyed rolls for it and goes on differently from there. No format bump (D-106 part 5): the new steps are
  `RollDice` (FeelNoPain, DeadlyDemise, DeadlyDemiseWounds), `OrderCasualties` and `SelectDeadlyDemise`, and an older
  file that meets one can't be converted (its later dice would differ). Four bot-game replays meet one and were
  regenerated on purpose with their generators: `m68_rosters_normal_bot_game.json`, `m87_objectives_bot_game.json`,
  `m89_cover_bot_game.json` and `m91_bot_game.json`. A script checked each against `git show HEAD:`: the same
  description, format and initial state, and the same steps up to the first `RollDice{DeadlyDemise}` (steps 413, 367,
  557 and 570), where the files diverge (the dice from there on differ). Every other replay stayed byte-identical (m73,
  m77, m90, m97 and m99 have the datasheets but destroy none of them; the seven older embedded-state replays write
  "Deadly Demise" without its X, which is reported, not resolved). New: `m104_feel_no_pain_deadly_demise.json`
  (`D106_Replay`, seed 13), with the abilities as stand-ins on V1.
- M105 (D-107): 24.33 Stealth, 24.24 Lone Operative and 24.13 Fights First are applied. No format bump (D-107 part 5):
  nothing is a step. No datasheet in `data/units/` has any of the three, but `m59_rosters_fixture_round1.json` embeds a
  state built before M103, whose Genestealers still list the "Stealth" BSData hides without Chameleonic (D-105): under
  M105 their cover changed the game at its round 2 volley (step 121). It was regenerated on purpose with its generator
  (`Replay.DISABLED_RegenerateReplays`), whose state now comes from the current `data/units/`: a script checked it
  against `git show HEAD:`, the same steps and expectation, the only difference the embedded ability names ("Stealth"
  gone, the X of Deadly Demise and Scouts in). The generator rewrites the other six older embedded-state replays (m60,
  m61, m62, m63, m65, m72) with their new names too; they were restored from git and kept byte for byte, as M103 did
  (none of them has one of the three). Every other replay stayed byte-identical. New: `m105_stealth_fights_first.json`
  (`D107_Replay`, seed 555), with Stealth and Fights First as stand-ins on V1's Termagants.
- M106 (D-108): **format 6.** The Resolve Pre-battle Abilities step (24.31 Scouts, 24.32 Scout Move) comes after
  deployment, and a format-6 replay records its answers (`SkipScoutMove`, or `StartScoutMove` and the scout move's
  steps). An older file whose game has a Scouts unit wholly within its zone after deployment (any game with the
  Genestealers' Scouts 8") meets the step it never answered, so formats 1 to 5 are converted: before each recorded step
  and at the end, each `PreBattleAbilities` decision is answered by skipping the scout move of the deciding side's
  lowest-id unit, unless the next recorded step answers it itself (a builder's format-1 inline Match records its own
  answers). `run_replay`, `with_roll_steps` (`with_roll_steps_from_format5`), `Timeline` and
  `GameSession::from_save_json` convert them; a file that never meets the step converts to itself.
  **No existing file was regenerated** (the user's "regenerate only the replays and pins that must change"): every
  replay stays byte for byte as format 5 and plays the game it recorded through the conversion. The checks that compare
  a generator's game with its file compare both converted (as before); the generators write format 6
  (`kReplayFormatCurrent`), and their bots' sessions skip the scout moves for a bot whose `scout` key is 0
  (`GameSession::set_auto_skip_scouts`), the conversion's own answers in the same places, so the bot-game files
  (m68, m77, m87, m88, m89, m91) match unchanged. The core builders of m59, m67, m86 and m90 skip the step themselves
  (`skip_scout_moves`, the same answers); m74's takes the first legal action there, the same skip. New:
  `m106_scouts_infiltrators.json` (`D108_Replay`, seed 106; format 6): V1's armies set up by hand, a Termagants unit
  infiltrating more than 8" from Side A's zone, the Intercessors' scout move 3" north undone for 24.32, 4" east standing,
  then the second Termagants unit's scout move; to Side A's first Move Units decision of battle round 1.
- M107 (D-109): **no format bump.** Attached units (19) are formed before the battle from a scenario's or an army
  list's `"attached_to"`, so no state before M107 holds one (its JSON `"attached"` is omitted when empty) and no older
  file meets a new decision; every rule changed for them gives a unit that isn't attached its old answer. Every replay
  stays byte for byte (format 6 or older, converted as before), and no generator check needed a regeneration: the two
  regenerated unit files (`chaos_lord.json`, `hive_tyrant.json`) gained only `"bodyguards"`, a datasheet field that no
  embedded state holds. New: `m107_attached_units.json` (`D109_Replay`, seed 107; format 6) from
  `tests/data/scenarios/m107_attached_24x24.json`: the Legionaries led by a Chaos Lord and the Tyrant Guard led by a
  Hive Tyrant, Side A's boltguns at the Tyranid unit (wounding on 5+ against the Tyrant Guard's T 8, 19.02), to Side
  B's first Move Units decision.
- M108 (D-110): **no format bump.** Actions (16) come from a state's `"actions"` (a scenario's block), which no older
  file has, so no older game is offered a `StartAction` and every new flag stays at its default (the After Shooting
  flag is set only with actions): every replay stays byte for byte. New: `m108_actions.json` (`D110_Replay`, seed 108;
  format 6) from `tests/data/scenarios/m108_actions_24x24.json`: the Intercessors start Test Beacon at the Shoot step
  and complete it in the End of Turn step; the Termagants shoot (then not eligible to start an action); to Side B's
  Shoot step after their attacks.
- M109 (D-111): **no format bump.** Rules that secure objectives (14.03) come from a state's `"secure_rules"` (a
  scenario's block), which no older file has, so nothing is ever secured in an older game and no new event appears:
  every replay stays byte for byte. New: `m109_secure.json` (`D111_Replay`, seed 109; format 6) from
  `tests/data/scenarios/m109_secure_24x24.json`: the Intercessors secure South at the end of their Movement phase
  (Test Hold), score it in battle round 2 and move off it onto Centre, which they take and secure (FAQ Q19) while South
  stays theirs; to Side A's Shoot step in battle round 2.
- M110 (D-112): **no format bump.** Units in strategic reserves (20.01) come from a state's `"reserves"` (a scenario
  unit's or an army list unit's `"reserves"`), which no older file has, so no older game meets an ingress move, a Rapid
  Ingress window or a Scouts set-up from reserves, and no new event appears: every replay stays byte for byte. New:
  `m110_reserves.json` (`D112_Replay`, seed 110; format 6, built with a paced Match) from
  `tests/data/scenarios/m110_reserves_44x30.json`: battle round 1 with the units in reserves not asked (20.03); in battle
  round 2 Side A's Intercessors make an ingress move along the east edge, its Chaos Terminators arrive by Deep Strike in
  the middle of the battlefield, and at the end of Side A's Movement phase Side B's Termagants arrive by Rapid Ingress
  (15.07); to Side A's Shoot step in battle round 2.
- M111 (D-113): **no format bump.** Transport capacities come from a datasheet's `"transport"` block and embarked units
  from a scenario unit's or an army list unit's `"embarked_in"`, which no older file has (none of `data/units/` is a
  TRANSPORT), so no older game meets an Embark decision, a disembark move, an emergency disembark or Firing Deck, and no
  new event appears: every replay stays byte for byte. New: `m111_transports.json` (`D113_Replay`, seed 111; format 6,
  built with a paced Match) from `tests/data/scenarios/m111_transports_44x30.json` (a test-only stand-in TRANSPORT,
  `tests/data/units/m111_stand_in_transport.json`): in battle round 1 Side A's transport fires its hull bolter and, by
  Firing Deck (24.14), the embarked Intercessor Sergeant's Bolt Rifle; in battle round 2 it makes a normal move 3" north
  and the Intercessors make a Rapid Disembark (18.04); to Side A's Shoot step in battle round 2.
- M114 (D-116): **no format bump.** Every new path needs an AIRCRAFT unit (23.01 places it in strategic reserves; 23.02
  puts it back there at the end of the opponent's turn as a repositioned unit), and no datasheet of `data/units/` is
  AIRCRAFT, so no older file meets one: every replay stays byte for byte. New: `m114_aircraft.json` (`D116_Replay`, seed
  114; format 7, built with a paced Match) from `tests/data/scenarios/m114_aircraft_44x30.json` (a test-only stand-in
  fighter, `tests/data/units/m114_stand_in_aircraft.json`, on each side, in reserves): in battle round 2 Side A's fighter
  makes its ingress move and shoots the stand-in jetbikes (its Intercessors hide the Termagants), Side B's makes its own, and at the end of Side B's turn Side A's goes
  back into strategic reserves; to Side A's Move Units step in battle round 3.
- M115 (D-117): **no format bump.** The GainMobile decision and its D6 are asked only of a Super-Heavy Walker unit, and
  `Base::hull` is new; no datasheet of `data/units/` has either, so no older file meets them: every replay stays byte for
  byte. New: `m115_super_heavy_walker.json` (`D117_Replay`, seed 115; format 7, built with a paced Match) from
  `tests/data/scenarios/m115_walker_44x30.json` (a test-only stand-in walker without a base,
  `tests/data/units/m115_stand_in_walker.json`): the walker gains MOBILE and walks 8" north through a dense wall 6" tall,
  then rolls its D6; to Side A's Shoot step in battle round 1.
- M116 (D-118): **no format bump.** The battle size is an army list's; a Strike Force custom battle's scenario is an
  ordinary scenario, so no older file changes. New: `m116_strike_force.json` (`D118_Replay`, seed 116; format 7, built
  with a paced Match): the two stock Strike Force lists' custom battle, every answer neutral, to Side A's Shoot step.
- M117 (D-119): **no format bump.** The app's 24.39 Damaged records a hit modifier rule only for a Damaged model, which
  no datasheet of `data/units/` has, so no older file meets it: every replay stays byte for byte. New: `m117_phase_steps.json` (`D119_Replay`, seed 117; format
  7, built with a paced Match) from M109's fixture (`tests/data/scenarios/m109_secure_24x24.json`) with the Intercessors
  given Damaged 1 and their sergeant at 1 wound: battle round 1, every phase's start and end steps of both turns, Test
  Hold's securing, the windows declined, the Intercessors' Bolt Rifles (the sergeant's at -1 to hit); to battle round 2's
  first decision.
- M118 (D-120): **no format bump.** A deployment map, the Attacker, objective kinds and a mission's name are written
  only when present, and no shipped scenario has any of them, so every replay stays byte for byte. New:
  `m118_search_and_destroy.json` (`D120_Replay`, scenario form: `tests/data/scenarios/m118_search_and_destroy_44x60.json`,
  seed 118; format 7, built with a paced Match): the rosters on the Search and Destroy map, Side B (the Defender) setting
  up first, its Screamer-killer by hand 0.1 mm from the cut-out circle, every other unit at the engine's proposal; to Side
  A's first Move Units decision.
- M119 (D-121): **no format bump.** A mission's state is written only when its mission has `"mission_state": true`, and
  no shipped scenario has it, so every replay stays byte for byte. New: `m119_mission_state.json` (`D121_Replay`, state
  form: the V1 battle with the Termagants 1" closer, mission state and two 3" objectives, one on the first Termagant and
  one on the first Intercessor; seed 119; format 7, built with a paced Match): every unit remains stationary and shoots
  with each model's first option; to the first decision of battle turn 4, where the history holds the start of the turn
  and the Termagants destroyed in battle turn 3 (battle turn 1's dropped).
- M120 (D-122): **no format bump.** An action's card fields, a `StartAction`'s subject and the performing records'
  subjects are written only when set, and no shipped scenario has a card action, so every replay stays byte for byte.
  New: `m120_mission_actions.json` (`D122_Replay`, state form: Side A's first Shoot step on
  `tests/data/scenarios/m120_card_actions_44x60.json` with six units moved by hand; seed 120; format 7, built with a
  paced Match): Booby Trap at the centre and at the north-east ruin, Vanguard Operation at the east craters, Surveil the
  Foe on the Screamer-killer, then B's Hive Tyrant's Sensor Sweep on the centre removing a marker at the end of its turn;
  to the first decision of battle turn 3.
- M121 (D-123): **no format bump.** A mission's cards and caps and the tally's card VP are written only when set, and no
  shipped mission has a card; D-084's house card is built in code from its block and scores as before, so every replay
  stays byte for byte. New: `m121_scoring.json` (`D123_Replay`, state form: Side A's first Shoot step on
  `tests/data/scenarios/m121_scoring_44x60.json` with the Chaos Lord moved onto the Centre; seed 121; format 7, built
  with a paced Match): every answer neutral; Test Dominance scores "more objectives than your opponent" at the end of
  Side A's turn 1 and 3 VP per objective as its battle round 2 Command phase ends; to Side A's round 2 Movement phase.
- M122 (D-124): **no format bump.** A card's rules and the selections owed are written only when set, and no shipped
  mission has a card, so every replay stays byte for byte. New: `m122_card_rules.json` (`D124_Replay`, state form: the
  start of the battle on `tests/data/scenarios/m122_card_rules_44x60.json`, every unit set up at the engine's proposal
  and the scout moves skipped; seed 122; format 7, built with a paced Match): each selection the first listed; Test
  Locate's five markers, Test Punishment's selections at the start of Side A's turns in battle rounds 1 and 2; to Side
  A's round 2 Movement phase.
- M123 (D-125): **no format bump.** The primary cards are attached at load into the mission's cards and the actions,
  as M121's and M120's were. New: `m123_primaries.json` (`D125_Replay`, state form: Side A's first Shoot step on
  `tests/data/scenarios/m123_primaries_44x60.json` with the Chaos Lord moved onto the Centre; seed 123; format 7, built
  with a paced Match): every answer neutral; Immovable Object scores 3 VP at the end of Side A's turn 1 and 5 VP for the
  Centre as its battle round 2 Command phase ends; to Side A's round 2 Movement phase.
- M124 (D-126): **no format bump.** New: `m124_primaries.json` (`D126_Replay`, state form: Side A's first Shoot step on
  `tests/data/scenarios/m124_primaries_44x60.json` with every unit parked by hand, the Chaos Lord on the Centre and Side
  B's first Genestealers in the South-west ruin; seed 124; format 7, built with a paced Match): Search and Scour scores 3
  VP at the end of Side A's turn 1; the Genestealers start Vanguard Operation at Side B's first Shoot step, complete it
  and score 4; Search and Scour's 4 for the Centre as Side A's round 2 Command phase ends; every other answer neutral; to
  Side A's round 2 Movement phase.
- M125 (D-127): **no format bump.** New: `m125_primaries.json` (`D127_Replay`, state form: Side A's first Shoot step on
  `tests/data/scenarios/m125_primaries_44x60.json` with Locate and Deny's five markers placed by Side B's neutral
  selection, every unit parked by hand and the Chaos Lord on the Centre; seed 125; format 7, built with a paced Match):
  the Lord starts Sensor Sweep, completes it at the end of Side A's turn, removes the first listed marker and Extract
  Relic scores 4; every other answer neutral; to Side A's round 2 Movement phase.
- M126 (D-128): **format 8** (`kReplayFormatMissionSequence`): a file may record a mission-pack game's roll-offs
  (`RollDice{RollOff}`) and the winner's `ChooseAttacker`. A format-7 file reads as format 8 with the same steps
  (`with_roll_steps`), and formats 1-6 convert to 8 as they converted to 7; 7 and 8 both play paced
  (`replay_format_paced`). No existing file changes (they stay format 7; the tests that read one name
  `kReplayFormatLastCoreStratagems`). New: `m126_mission_pack.json` (`D128_Replay`, scenario form:
  `tests/data/scenarios/m126_mission_pack.json`, seed 126; format 8, built with a paced Match): two tied roll-offs,
  Side B's win and its choice of itself as the Attacker; it stops at step 8's first set-up, before M127's step 6.
- M127 (D-129): no format change (a file may record `ChooseSecondaryMissions`, `RollDice{SecondaryDraw}` and
  `ResolveSecondary`, all format 8). New: `m127_secondaries.json` (`D129_Replay`, scenario form:
  `tests/data/scenarios/m127_secondaries.json`, seed 127, format 8): steps 5 and 6 (Side A Tactical, Side B Fixed), the
  armies set up, the first turn, Side A's two draws and the end of its Command phase; it stops as Side A's Movement
  phase starts.
- M128 (D-130): no format change (a `SelectCardItems` answer or decision may carry `objective`, omitted when absent).
  `tests/data/scenarios/m126_mission_pack.json` now names frozen copies of M126's matrix and mission (no secondary deck),
  so `m126_mission_pack.json` is unchanged. New: `m128_secondaries.json` (`D130_Replay`, scenario form:
  `tests/data/scenarios/m128_secondaries.json`, seed 128, format 8): steps 5 and 6 (both players Tactical), the armies
  set up, the first turn (Side B's, by the roll-off), Side B's two draws from the 18 cards and the end of its Command
  phase; it stops as Side B's Movement phase starts.
- M129 (D-131): no format change (an objective's `"shape"`, a polygon, is written only for a polygon objective). New:
  `m129_polygon.json` (`D131_Replay`, scenario form: `tests/data/scenarios/m129_polygon_objectives.json`, seed 129,
  format 8): a mission-pack game on `tests/data/layouts/m129_polygon.json` (five rectangular objectives, two turned 45
  degrees): the roll-offs, the armies set up and the first turn's Command phase; it stops as the first Movement phase
  starts.
- M133 (D-135): no format change. New: `m133_custom_mission_pack.json` (`D135_Replay`, the initial state embedded:
  `mission_pack_battle_scenario` of the two stock Strike Force lists, Reconnaissance against Priority Assets on
  `data/layouts/priority_assets_vs_reconnaissance_2.json`, seed 133, format 8): the roll-offs, both players Tactical, the
  armies set up by hand at core's proposals, the first turn's Command phase with its draws; it stops as the first
  Movement phase starts.
- M134 (D-136): no format change. New: `m134_mission_pack_bot_game.json` (`M134_Replay` in `wh40k_ai_tests`), a whole
  bot game at the default weights (`mission_forecast` 1) from the test-only fixture
  `tests/data/scenarios/m134_mission_pack.json` (the stock Incursion lists with their leaders attached, Disruption
  against Priority Assets on the matchup's first layout; written by the same generator, and `TheFixtureIsTheStockListsOnThePack`
  checks it is what `mission_pack_battle_scenario` makes now), seed 134, format 8: the roll-offs, the secondaries,
  Locate and Deny's selection and five battle rounds scored by the cards. Its `TheSavedFileMatchesTheGame` checks it is
  what the bot plays now, so a bot change that changes mission-pack play regenerates it on purpose.
- M151 (D-153): no format change. New: `m151_army_rules.json` (`D153_Replay`), the first replay with army rules on: a
  battle of a Chaos Legionaries unit against Termagants with the stock lists' records, seed 151, format 8: Hyper
  Adaptations' choice at the start of the first battle round (Hive Predators), Focus of Hatred's selection, the faction
  stratagem Black Crusade at the start of side A's Movement phase (`UseStratagem` `record:9`), an advance and the
  Legionaries' Boltguns at the Termagants; it stops as the Charge phase starts. It uses a stratagem, so
  `D095_Closure` checks it paced only.
- M162 (D-168): no format change. New: `m162_marks_of_chaos.json` (`D168_Replay`), army rules on with the Pactbound
  Zealots detachment: CHAOS UNDIVIDED Legionaries (the mark, format 2's unit `"mark"`, read into the unit's keywords)
  against ten Termagants, seed 162: the faction stratagem Profane Zeal just after they are selected to shoot (its
  TARGET a CHAOS UNDIVIDED unit), then their boltguns at the Termagants; it stops as the Charge phase starts.
- M164 (D-170): no format change. New: `m164_unholy_bloodshed.json` (`D170_Replay`), army rules on: five Possessed
  engaged with ten Termagants from the start, with the stock CSM list's records and the Possessed's own, seed 164: a
  Dark Pact just after they are selected to fight, then their datasheet ability Unholy Bloodshed (a `UseRule` in the
  new window just after the pact, `AfterRuleUsed`); it stops as side A's Fight phase ends. It uses rules in windows,
  so `D095_Closure` checks it paced only.
- M165 (D-171): no format change. New: `m165_swarming_masses.json` (`D171_Replay`), army rules on with the Unending
  Swarm detachment: fifteen Termagants 12" from five Legionaries, with the stock Tyranid list's records, seed 165: the
  faction stratagem Swarming Masses just after they are selected to shoot ([SUSTAINED HITS 1], critical hits on 5+ with
  fifteen models), then their fleshborers at the Legionaries; it stops as the Charge phase starts. `D095_Closure` checks
  it paced only.
- M168 (D-174): no format change. New: `m168_malign_sacrifice.json` (`D174_Replay`), army rules on: a Dark Apostle
  with two Dark Disciples 0.5" from ten Termagants, with the stock lists' records, seed 168: at the start of side A's
  Fight phase its unit uses Malign Sacrifice on the Termagants (a `UseRule`, the enemy unit selected, the D6), and one
  Dark Disciple is destroyed (D-174's first in model order); it stops there. `D095_Closure` checks it paced only.
  Every older replay stays byte for byte: the generators of `m162_marks_of_chaos.json`, `m163_chaos_cult.json`,
  `m165_swarming_masses.json`, `m166_harpooned.json` and `m167_searing_flames.json` build their games from the stock
  lists' rules, which now include some of M168's records (Eye of the Gods in Pactbound Zealots, the Norn Assimilator's
  Singular Purpose, ...), so they leave M168's rules out (`without_records(..., m168_rule_names())`, D-174 section
  10, as M148-M151 kept earlier milestones' tests) and still play the games their files recorded.
- M168b (D-175): no format change. New: `m168b_seed_spore_mines.json` (`D175_Replay`), army rules on: three Biovores
  30" from five Legionaries, with the stock lists' records, seed 1682: in side A's Shooting phase the Biovores are
  selected to shoot the Legionaries and use Seed Spore Mines (a `UseRule`): no attack is made, and a new Spore Mines
  unit of three models is added to the army and set up where the engine proposes (a `SetUpByRule`'s `DeployUnit`); it
  stops there. `D095_Closure` checks it paced only.
- M181 (D-198): no format change. New: `m181_devout_push.json` (`D198_Replay`), army rules on: the Vow-Sworn
  Crusaders' Sword Brethren 1" from ten Termagants, with the Black Templars' and the stock Tyranids' records, seed 181:
  at side A's first Pile In decision the Sword Brethren use DEVOUT PUSH, then start their pile-in move, its D3+3" rolled
  as it starts (a `RollDice{FightMove}` step), and commit it where they stand; it stops there. `D095_Closure` checks it
  paced only. A later milestone that adds records to those catalogues changes the generator's game (record indices),
  not the saved file: keep its rules out as M168 did (`without_records`).
- M181b (D-199): **format 9** (`kReplayFormatReopenedWindows`): a file may record an answer to a window opened again
  once a core stratagem's effect is resolved (D-199 W1, `StratagemWindow::reopened`). A file of formats 3 to 8 never
  met it, so replaying one declines it (as D-097, D-099 and D-114 decline the windows of their day), and
  `with_roll_steps` writes the decline as a step; no existing file changes (the tests that read a format-8 file name
  `kReplayFormatMissionSequence`). `m110_reserves.json` (format 6) meets one at its last step, the End of Movement
  window after Rapid Ingress (Side B can still use Fire Overwatch there), and declines it (`D199_Format`). New:
  `m181b_primarch.json` (`D199_Replay`, format 9), army rules on: Lion El'Jonson and an
  Intercessor Squad against ten Termagants (Inner Circle Task Force), seed 1812: at side A's first Command phase the
  Lion uses Primarch of the First Legion and selects Mist-wreathed Shadow Realms and Martial Exemplar (a
  `ChooseRuleOption` of a set of two options), then uses Mist-wreathed Shadow Realms (into Strategic Reserves as a
  repositioned unit); in that turn's Move Units step, battle round 1, he makes an ingress move where the engine proposes;
  it stops there. `D095_Closure` checks it paced only. Every other replay is byte for byte the same. `m181_devout_push.json`'s generator keeps M181b's rules out (`without_records`).
- M207 (D-237): no format change. New: `m207_orders.json` (`D237_Replay`), army rules on: a Cadian Castellan and Cadian
  Shock Troops against ten Termagants 12" away, side A first, seed 207: in side A's first Command phase the Castellan
  issues Take Aim! to the Shock Troops and no second Order (Voice Of Command, a `UseRule`, then
  `ChooseRuleOption`s), and in its Shooting phase they shoot with BS improved by 1; it stops once their attacks are
  resolved. `D095_Closure` checks it paced only. Every other replay is byte for byte the same.
- M208 (D-238): no format change. New: `m208_hasty_extraction.json` (`D238_Replay`), army rules on: a Cadian Castellan
  beside a Chimera (Kasrkin aboard) against ten Termagants, side B first, seed 211: in side B's first Charge phase the
  Termagants select the Castellan as their charge target, side A uses HASTY EXTRACTION, the Castellan embarks and the
  Termagants select their charge targets again, where it stops. `D095_Closure` checks it paced only. Every other replay is
  byte for byte the same; `m207_orders.json`'s generator keeps M208's rules out (`without_records`, `m208_rule_names`).
- M209 (D-239): no format change. New: `m209_tremor_quake.json` (`D239_Replay`), army rules on: a Banehammer against three
  units of ten Termagants and a Carnifex, side A first, seed 209: in side A's first Shooting phase its tremor cannon targets
  one unit, and it and the other unit within 3" of it take battle-shock tests before the attacks; it stops once those are
  resolved. Every other replay is byte for byte the same; the generators of `m207_orders.json` and
  `m208_hasty_extraction.json` keep M209's rules out (`m209_rule_names`).
- M211b (D-244): no format change. `m207_orders.json`, `m208_hasty_extraction.json`, `m209_tremor_quake.json` and
  `m210_long_tail.json` are regenerated on purpose: the Cadian Castellan's "Orders" record in their starting states gained
  `"who": "this_model"` (D-244 section 2), the only difference in each; their steps are the same. Every other replay is byte
  for byte the same.
