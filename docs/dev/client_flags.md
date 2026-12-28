# Client command-line flags (screenshots, cloud sessions)

Moved verbatim from `CLAUDE.md` in M84. `CLAUDE.md` keeps a pointer here; read this file when the task needs it.

The client's mouse input can't be scripted, so in a cloud session check the UI through the logic-level tests (`wh40k_client_tests`) and screenshots under `xvfb-run`. The client's flags for this are `--screenshot <file.png>`, `--steps <n>` (click the first decision button n times), `--select <unit id>`, `--select-model <model id>`, `--seed <n>` (fixes the seed; without it each game's seed is random, D-038), `--scenario <file>` (default `data/scenarios/incursion_terrain_44x60.json` since M88; the objective scenario M86–M87), `--replay <file>`, `--frame <n>`, `--zoom <px per mm>`, `--dice <n>` (1 keeps the dice pop-ups that the `--steps` rolls made, 2 also reveals the first; they're dropped otherwise, D-033) `--menu 1` (shows the start screen, which any other flag skips; D-055), `--bot A|B|both|none` (the sides the bot plays; one bot since M85, D-085, so no `--bot-level`: an old command line that passes it runs with it ignored, as any unknown flag), `--bot-speed slow|normal|fast|instant` and `--bot-steps <n>` (after `--steps`, runs up to n bot decisions at once before the first frame, stopping at a human's decision; `--steps` itself stops at a bot's decision; D-054; it prints `bot-steps: <taken> of <n> bot actions taken` to stdout, which `package.ps1`'s second smoke test checks, M45). Flags added in M59–M70 for screenshots:
- `--load <save.json>` starts on a saved game. It can't be combined with `--scenario`, `--replay` or `--seed`.
- `--pick-dice <i,j,...>` picks wound dice in the first re-roll pop-up. Since M95 it also picks Command Re-roll's die
  (D-096) on the first card or pop-up of a window that has dice to pick.
- `--pick-models <id,...>` picks models in the first casualty pick. Since M98 the first id also chooses the model at
  15.05 / 15.06's selection on the board (D-100).
- `--click-units <id,...>` clicks units on the board and opens the last target's weapon menu.
- `--turn <model>:<deg>[:<dx>,<dy>]` makes a scripted turned drag of an oval model.
- `--window <w>x<h>` opens the window at that size instead of maximized.

Flags added in M75–M76 (custom battles, D-082):
- `--builder 1` opens the army builder. With it, `--select <unit id>` selects a builder unit (its id in the battle,
  side A's units first) and `--open-slot <group>:<slot>` opens one of its wargear combos.
  The builder shows one side at a time (D-190 part 33): the selected unit's, else Side A.
- `--army-a <file>`, `--army-b <file>` (army lists; a side without one keeps its starting army: the matched
  pair at Incursion, D-297), `--first A|B` and `--deploy auto|hand` start a custom battle, or preload the builder with `--builder 1`. They can't be combined with
  `--scenario`, `--replay` or `--load`, and `--builder 1` not with `--menu 1`.
- `--deploy-unit <unit>:<dx>,<dy>[:<model>:<x>,<y>]` starts placing that unit by hand in its side's first
  deployment decision, moved from core's proposal (inches), one model optionally put at (x, y). `--turn` also turns
  a model being placed.

Flag added in M133 (the client for missions, D-135):
- `--mission-pack <a>,<b>[,<layout 1-3>]` plays the custom battle on the mission pack: Side A's and Side B's force
  dispositions (`take_and_hold`, `purge_the_foe`, `reconnaissance`, `priority_assets`, `disruption`) and the matchup's
  layout (1-3 in the matrix's order, default 1). With `--army-a` / `--army-b` (or the stock lists) it starts the game
  (the roll-off for the Attacker first); with `--builder 1` it preloads the New battle page's mission (D-190 part 33: the builder has none). `--first` and
  `--deploy` don't apply (the roll-offs decide the first turn, every unit is set up by hand).

Flags added in M140 (the army builder for every faction, D-142), with `--builder 1`:
- `--open-add A|B[:<search>]` shows that side with its add-unit list's search box filled with `<search>`.
- `--open-detachments A|B` opens that side's detachments combo (the side's list must be a roster: an `--army-a` /
  `--army-b` file in format 2).
- `--army-a` / `--army-b` take an army file of any faction catalogue (its `"faction"` the faction index's id, such as
  `imperium_blood_angels`). `M140_Screens.DISABLED_WriteRostersForScreenshots` writes two format-2 rosters (Blood Angels,
  Orks) with `WH40K_SCREEN_DIR`.

Added in M141 (importing a roster, D-143):
- `--army-a` / `--army-b` also take a roster exported by New Recruit or BattleScribe (`.ros`, `.rosz` or New Recruit's
  JSON), imported as the builder's Import does (its faction, the battle size the export's). For screenshots:
  `--builder 1 --army-a tests/data/rosters/m141_mismatches.ros --army-b tests/data/rosters/m141_orks_incursion.rosz`
  (the import line in the box under each side's units; its tooltip lists the entries not imported).

Flag added in M95 (reaction windows, D-096):
- `--dice-popups 0|1` sets "Show dice pop-ups" for the run (a scripted run's defaults have it on). With 0 a human's
  rolls are made for them and a window after a roll shows in its own pop-up.


None of these submits an action. While dragging an oval model, Q / E turn it 15° and Shift+wheel turns it 5°. A run with any flag uses the default settings and never reads or writes `vibehammer_settings.json`. `--steps` only clicks panel buttons, so it can't reach decisions made by clicking the board (picking shooters, targets, charges), or the rolls they lead to. M94 (D-095): a human's roll waiting with the dice pop-ups on (the default) counts as a decision: `--steps` presses its Roll as the pre-roll card's button would (one step per roll; a bot's rolls are made by the session and don't count, nor for `--bot-steps`). To screenshot a pre-roll card, `--load` a save waiting for a roll (`M94_Screens.DISABLED_WriteSavesWaitingForARoll` writes two, with `WH40K_SCREEN_DIR`); `--steps 1 --dice 2` then shows the card rolled. M95 (D-096): a human's window counts as a decision too: `--steps` declines it, as "Keep the roll" on its card would. `M95_Screens.DISABLED_WriteSavesWaitingForAWindow` writes four saves:
- waiting for Side A's hit rolls: `--steps 1 --dice 2 --pick-dice 1` shows the rolled card with its window's buttons, a die picked and the gold critical dice;
- at Side A's window after them, with no card: the window's pop-up;
- waiting for Side B's save rolls: `--steps 1 --dice 2` shows the defender's window;
- at Insane Bravery's window: the battle-shock roll's face-down card with the stratagem.

M96 (D-097): the windows that follow no roll wait in the decision panel, one button per stratagem, mode and unit, the
decline first (so `--steps` declines them). `M96_Screens.DISABLED_WriteSavesWaitingForTheNewWindows` writes five saves,
each shown by `--load <save> --screenshot <png>`:
- at Side B's Fire Overwatch window (V1, the Intercessors stationary);
- at its snap shot: the shot editor with every Termagant at the Intercessors ("using snap shooting (15.09)");
- waiting for the snap shot's hit rolls: `--steps 1 --dice 2` shows the card, "Need 6 to hit (snap shooting, 15.09)",
  its 6s green, not gold;
- at Heroic Intervention's window, Leap to Defend and Into the Fray with their costs;
- at Counteroffensive's window, after the Intercessors have fought.

M97 (D-099): 15.05 Explosives is a button in the Shoot step's action bar ("Explosives (1 CP): <unit>", its unit
outlined in gold while hovered); after it, and after 15.06 Crushing Impact (its window as M96's, just after a charge
move), a bar asks for the enemy unit, one button per enemy unit with its first legal model (Crushing Impact's with the
model's T), the enemy unit and the model outlined in gold while hovered. `--steps` takes the first button. A side that
declines a stratagem ("Offer stratagems" off, or a bot whose key is 0) is never shown its answers
(`GameSession::legal_offered`). `M97_Screens.DISABLED_WriteSavesWaitingForTheNewSteps` writes six saves, each shown by
`--load <save> --screenshot <png>`:
- at Side A's Shoot step (V1, the Termagants 6" away), with the Explosives button;
- at its selection (one button: the Termagants);
- waiting for its six D6: the face-down card ("6 dice: each 4+ is 1 mortal wound on Termagants"); `--steps 1 --dice 2`
  shows it rolled;
- at Side B's Crushing Impact window, just after the Hive Tyrant's charge (the monsters fixture);
- at its selection ("Legionaries 2 (model 37, T10: 10 dice)");
- waiting for its ten D6: `--steps 1 --dice 2` shows the card, the 5+s green, the 1s failed and the rest grey.

M98 (D-100): the selection is also picked on the board. Its enemy units and the stratagem's unit can be clicked, and
every other unit is grey. A click on an enemy unit submits its answer: the chosen model's, or else the first legal
model's. A click on a model of the stratagem's unit first chooses that model (a gold fill and ring); a second click or
Esc drops it. A model in no answer is dimmed. Hovering a grey enemy unit gives the engine's reason ("Can't be picked:
15.05: unit 11 is not within 8" of model 8"). The bar keeps its buttons, narrowed to the chosen model's answers.
`M98_Screens.DISABLED_WriteSavesWaitingForTheSelection` writes two saves:
- Explosives' selection in the monsters fixture (Side A first), with the Hive Tyrant within 8" of the rank's east end
  and the Tyrant Guard of its west end. `--pick-models 8` chooses model 8 (the bar then has only the Tyrant's button,
  and the Guard turns grey); `--zoom 1.5` shows the rank;
- Crushing Impact's selection after the Hive Tyrant's charge; `--pick-models 37` chooses the Tyrant's model.

A bad flag value exits with code 2. A full game by mouse still needs a manual run on Windows.

M99 (D-101): [DEVASTATING WOUNDS]' mortal wounds are picked like any casualties (06.02 in the prompt): a click takes one
critical wound's damage, and the excess over the model's wounds is lost. No new screen or flag.
`M99_Screens.DISABLED_WriteSaveWaitingForTheMortalWounds` writes a save waiting for them (two critical wounds of D 3 on
the Intercessors); `--load <save> --pick-models 2 --screenshot <png>` shows the first pick. The M99 replay
(`tests/replays/m99_critical_wounds.json`) opens with `--replay`.

M101 (D-103): Indirect shooting is one more shooting type in the Shoot step (its template is listed after Normal
shooting for a unit with an [INDIRECT FIRE] weapon), and the [PRECISION] decision is a row of buttons in the action bar
("Precision: model N (W wounds left)" for each CHARACTER an attacking model can see, then "No Precision target"). No new
flag.

M102 (D-104): a melee weapon's random A is rolled before its targets: at the melee declaration the action bar shows a
"Roll attacks: <weapon> (<A>) xN" button (the engine's offer of every engaged model's random-A weapons); its roll has a
dice card ("Attack dice", 04.02), and the declaration then offers each weapon with its rolled A. A random [SUSTAINED HITS]
X has its own card ("Sustained hits", 24.36) after the hit rolls. 24.23's choice is a row of buttons ("Lethal hits: N
wound automatically" down to "Lethal hits: roll to wound for all"). No new flag.

Flags added in M129 (the terrain editor, D-131):
- `--layout-editor <file>` opens the terrain editor on a layout file (`"kind": "vibehammer-layout"`) in place of the
  game; a file that does not exist starts a blank layout on Hammer and Anvil. It can't be combined with the game's
  flags. `--select <n>` selects the editor's n-th item (the objectives, then the areas not linked to one, then each
  area's features) and `--screenshot <png>` saves a frame.
- `--reference <png>` draws a layout image under the battlefield and `--reference-board x0,y0,x1,y1` gives the
  battlefield's pixels in it (inclusive; default the gdmissions images' 270,759,1382,2277; their "-portrait" files use
  267,764,1384,2288).
In the editor the mouse drags items, corners, vertices and a turn handle (one undo step each); the right or middle
button pans and the wheel zooms; R / Shift+R turn 15 degrees (Ctrl: 1), the arrows move by the snap, M makes a copy
turned 180 degrees about the centre, Delete removes, Ctrl+Z undoes and Ctrl+S saves. The side panel shows core's
problem with the layout, if any (`layout_preview_state`), and the selected item's exact rectangle.

Added in M145 (the rules inventory, D-147):
- `--army-rules 0|1` sets the New battle page's "Army rules" switch (on by default) for a custom battle (`--army-a`,
  `--army-b`, `--first`, `--deploy`, `--mission-pack`) or the builder (`--builder 1`): on, the battle carries each
  side's rules inventory (`GameState::army_rules`), read by the pre-game notice and the datasheet window's labels.
- `--open-notice 1` opens the pre-game notice over the game the run starts (an interactive battle start opens it
  itself; a scripted run doesn't).

Added in M211b (the client for Astra Militarum, D-244):
- On Linux the mouse can be scripted after all: under `Xvfb`, fake events sent through `libXtst.so.6` (`XTestFakeMotionEvent`,
  `XTestFakeButtonEvent`, `XTestFakeKeyEvent`, from Python's `ctypes`) reach the client, and `import -window root` takes the
  picture. Leave about half a second after each click.
- `--marker-at <x>,<y>` (inches) puts the spot a rule's marker is being placed on there instead of at the mouse: the
  Deathstrike's 6" circle with the units in it, and the panel's list of them.
- `M211b_Screens.DISABLED_WriteSavesOfTheOrdersAndTheMissile` (with `WH40K_SCREEN_DIR`) writes the saves to look at them
  with `--load <save> --screenshot <png>`: issuing an Order, an Order in effect (with `--open-stratagems A` and
  `--open-sheet`), the marker being placed (with `--marker-at`) and the missile aimed.

Added in M153 (the client for army rules, D-155):
- `--open-stratagems A|B` opens the stratagem drawer (S in the game, D-190 part 28) on that side: the stratagems usable
  now, later this turn and not this turn. The drawer exists only with army rules on.
- `--open-sheet <unit id>` opens that unit's datasheet window from the first frame (D-190 part 5: its rough scores).
- `M153_Screens.DISABLED_WriteSavesWithArmyRules` writes seven saves with the stock lists' rules (run it with
  `WH40K_SCREEN_DIR=<dir> wh40k_client_tests --gtest_also_run_disabled_tests --gtest_filter=M153_Screens.*`), each
  shown by `--load <save> --screenshot <png>`: `m153_start.json` (with `--open-notice 1`: the pre-game notice; without:
  the Synapse aura's ring and the marked Termagants), `m153_shoot_step.json` (with `--click-units 1,2`: the boltguns'
  preview with Focus of Hatred's re-roll, and LET THE GALAXY BURN's card), `m153_dark_pact_window.json` (the "Use Dark
  Pacts?" window and its card), `m153_dark_pact_choice.json` (its choice), `m153_swarm_window.json` (ENDLESS SWARM's
  card with Will of the Hive Mind; with `--open-stratagems B` the list), `m153_hit_roll.json` (a hit roll's card with
  Focus of Hatred's re-roll) and `m153_wound_roll.json` (the Termagants' wound roll card with "Synapse: S +1").
- With army rules on, a cards window at the board's top right shows the cards of a human's decision (hover a button
  for M149's tooltip card too), and the rings list gains "Aura" (22.01; the tooltip inside a ring names it and the units
  in it).
- D-159 (playtest items 4 and 5): `D159_Screens.DISABLED_WriteSaves` (with `WH40K_SCREEN_DIR`) writes
  `d159_snap_shoot.json` (Fire Overwatch's snap shooting waiting: the board picks its target) and `d159_attack.json`
  (a volley waiting for its hit roll: the attack lines and banner), each shown by `--load <save> --screenshot <png>`.
