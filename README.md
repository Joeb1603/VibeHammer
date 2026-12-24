# VibeHammer

A Warhammer 40,000 (11th edition) skirmish for Windows. It is a deterministic C++20 rules engine with a 2D
top-down client that follows the core rules, played hotseat or against a bot. It plays the mission pack too: force
dispositions, the primary and secondary mission cards and the pack's 45 layouts (see [The mission pack](#the-mission-pack)).

The default scenario is **Incursion terrain** (`incursion_terrain_44x60.json`), two armies on a 44" x 60" portrait
battlefield with terrain:
- **The armies.** The Chaos Space Marines field a Chaos Lord, two squads of Legionaries, Chaos Terminators and
  Havocs. The Tyranids field a Hive Tyrant, Termagants, Genestealers, Tyrant Guard, two Screamer-killers and a
  Tyrannofex.
- **The objectives.** There are three: a 12" Centre and a 6" home area for each side. At the end of every phase and
  turn, the side with more Objective Control (OC) in an area controls it.
- **Scoring.** From battle round 2, each side scores in its own Command phase for the areas it controls:
  - the Centre, 1 VP;
  - its own home, 4 VP;
  - the enemy's home, 8 VP.

  After battle round 5 each side also scores 1 VP per 25 points it has destroyed.
- **Winning.** Wiping the other side out still wins. Otherwise the most VP wins, and points destroyed settle a tie.
- **Terrain** (2D: footprints on the battlefield, no floors). The objective areas are terrain areas: a ruin of two
  5" L-shaped walls stands in the Centre and a crater in each home. Ruins stand south-west and north-east, barricades
  south-east and north-west, and craters on the long edges.
  - **Moving:** no model ends a move on a wall or barricade. Only INFANTRY (and BEASTS, SWARM, MOBILE) moves through
    dense walls over 2" tall; monsters go round them.
  - **Seeing:** an area with walls or barricades blocks sight through it, unless one of the two models is in it.
    Dense walls block sight everywhere.
  - **Cover:** infantry in an area, or targets partly hidden behind terrain, worsen the shooter's BS by 1.
  - **Hidden:** infantry in a ruin that didn't shoot this turn or last can only be seen from within 15".

  Hover an area for its rules.

The start screen's Scenario list has the other scenarios:
- **Incursion objectives** (`incursion_objectives_44x60.json`): the same battle without terrain.
- **V1 skirmish** (`v1_skirmish.json`): one unit each on a 24" x 24" board.
- **Strike** (`strike_44x60.json`): three Intercessor Squads against four units of Termagants on a full-size
  60" x 44" battlefield.
- **Incursion** (`rosters_44x60.json`): the same armies with no objectives. The side that destroyed more points
  wins.

A **custom battle** plays the objective mission over the same terrain with armies you build yourself, set up
automatically or by hand, or a game of the mission pack (below).

On the board, each unit has its own shade of its side's colour and a number.

![Bot vs bot: the Termagants advance away from the Intercessors](docs/images/bot_vs_bot.png)

## Download and play

Get `VibeHammer-vX.Y.Z-windows-x64.zip` from the [Releases](https://github.com/Joeb1603/VibeHammer/releases)
page, unzip the whole folder and run `VibeHammer.exe`. If SmartScreen warns you, click "More info" and then
"Run anyway". The start screen offers these modes:

- **Play hotseat:** two players share the computer.
- **Play vs bot:** you choose your side.
- **Watch bot vs bot**, with Pause (key P), Step (key N) and the bot speed.
- **Custom battle...:** the army builder (below). Each side builds an army, then you play hotseat, against
  the bot or bot vs bot.
- **Continue saved game** or **Watch a replay**.

Follow the decision panel at the top of the screen. Click the board to pick units, targets and casualties,
and drag models to move them. While you drag a model on an oval base (the Tyrannofex), Q and E turn it 15°
and Shift+mouse wheel turns it 5°. Every roll shows in a dice pop-up, and you make your own rolls: each waits for
you to press Roll (with "Show dice pop-ups" off, they are made for you). When you could use a stratagem the game
asks you: Command Re-roll on the card of a roll you just made (click a die, then "Command Re-roll"; "Keep the roll"
goes on), and Insane Bravery on a battle-shock roll's card. In your opponent's turn the decision panel offers Fire
Overwatch at the end of their Movement phase, Heroic Intervention (in either mode) at the end of their Charge phase and
Counteroffensive just after one of their units has fought, one button per unit. In your own Shooting phase the action
bar offers Explosives for a unit with grenades, and just after your monster ends a charge move the panel offers Crushing
Impact; each then asks for the enemy unit: click it on the board (to choose the model that throws or rolls, click
that model first), or use its button. Rapid Ingress is offered at the end of your opponent's Movement phase, Epic
Challenge just after one of your CHARACTER units is selected to fight, and Smokescreen at the start of your opponent's
Shooting phase. With "Offer stratagems" off you are never asked. The event log cites the rule number behind each step.

Before the battle, the army builder can attach a leader to a bodyguard unit and place units in strategic reserves.
After deployment, units with Scouts can make a scout move; from battle round 2 units in reserves arrive in your
Movement phase.

## The mission pack

In a custom battle, choose **Mission pack** on the Mission row. Then pick a force disposition for each side (Take and
Hold, Purge the Foe, Reconnaissance, Priority Assets or Disruption) and one of the matchup's three layouts:
- **The cards.** The pairing gives each side its primary mission card (25 in all). Each player chooses Tactical
  secondaries (two drawn each Command phase from the 18 cards, swapped once for 1 CP, discarded for CP) or two Fixed
  ones; the choice stays secret until both have chosen. Cards score VP when their conditions are met, within the
  mission's caps.
- **The battlefield.** The layout sets the deployment map, the objectives (each on a terrain baseplate) and the
  ruins and obstacles. Units start some cards' actions (Sabotage, Cleanse, Sensor Sweep, ...) in the Shooting phase,
  and the cards place operation markers and tags, drawn on the board.
- **The sequence.** A roll-off decides the Attacker and Defender, the Defender sets up first, a roll-off decides the
  first turn, and all five battle rounds are played: the most VP wins, equal VP is a draw.
- **The Mission panel** in the sidebar shows both primaries and each secondary card with its VP per battle round, the
  hand and the deck, and each card's rules in words.
- **The bot** plays the missions: it values each objective by the VP the cards in play give for controlling it, its
  own and the enemy's (M134). It takes the first option for its secondaries and starts no mission actions yet.

The layouts were measured from the mission pack's images with the layout editor (`--layout-editor <file>`, optionally
`--reference <png>`; `docs/dev/client_flags.md`), which edits a layout's terrain and objectives and saves the file.

## What's implemented

- **The full turn:** the Command, Movement, Shooting, Charge and Fight phases and end of turn, over five
  battle rounds. This includes battle-shock, the attack sequence (hit, wound, save, damage), allocation
  groups, and pile-in and consolidation.
- **Geometry:** distances are measured edge to edge between bases, with 2" Engagement Range and unit
  coherency. Moves are checked along their whole path, not only where they end. Oval bases have a facing
  and can turn as they move.
- **Weapon abilities:** every one of the core rules: Assault, Heavy, Pistol, Rapid Fire, Blast, Torrent, Hazardous,
  Sustained Hits, Extra Attacks, Twin-linked, Ignores Cover, Anti, Devastating Wounds, Melta, Lance, Lethal Hits,
  Psychic, Cleave, One Shot, Indirect Fire and Precision (M99–M102). Twin-linked asks which wound rolls to re-roll when
  one fails. Random Damage (D6, D6+1, ...) and random Attacks are rolled as the attack resolves. A weapon with a
  datasheet's own ability can't be selected yet.
- **Monsters and vehicles:** they can move through enemy infantry. They can also shoot, and be shot at,
  while in Engagement Range.
- **Stratagems:** both sides gain 1 Command Point (CP) in each Command phase and spend it on Command Re-roll
  (re-roll one die just after one of your rolls, or a whole charge roll), Insane Bravery (pass a battle-shock
  test, once per battle), and in the opponent's turn Fire Overwatch (a unit snap shoots: one target within 24", only
  6s hit), Heroic Intervention (a unit charges: Leap to Defend at a unit that charged, or Into the Fray for 2 CP at
  any unit within 6", the roll at most 6) and Counteroffensive (2 CP: a unit fights next, with Fights First). In your
  own turn, Explosives (a model of a unit with grenades throws at an unengaged enemy unit within 8" that it can see: six
  D6, each 4+ a mortal wound; the unit can still shoot) and Crushing Impact (just after a monster or vehicle ends a charge
  move: a D6 per point of its T, each 5+ a mortal wound on an enemy unit engaged with it, each 1 one on itself, at most 6
  each). Rapid Ingress (a unit in strategic reserves arrives at the end of the opponent's Movement phase), Epic
  Challenge (a character's melee weapons gain [PRECISION] for the phase) and Smokescreen (cover from smoke) are in too:
  every core stratagem.
- **The bot** (`src/ai`) plays only through the same validated actions a human uses, and it never sees the
  game's future dice. It plans its shooting, charges, fights and moves from the odds, and it uses Command Re-roll
  where the odds say a re-roll is worth the CP and Fire Overwatch where a snap shot is (Insane Bravery, Heroic
  Intervention, Counteroffensive, Explosives and Crushing Impact are tuning switches, off). (Until M85 there were three
  levels, Easy, Normal and Hard; the one bot is Normal. The others are in git under the tag `bots-three-levels`.)
- **Custom battles:** an army builder for Chaos Space Marines against Tyranids at Incursion size (1000
  points) or, since M116, Strike Force size (2000 points) on the 44" x 60" battlefield. Points by unit size and wargear, unit sizes, wargear options and
  their limits, and copy limits come from BSData and are enforced; every army needs a CHARACTER. Options
  with a weapon the engine can't play yet are greyed out with the reason. Lists can be saved and loaded,
  and you choose who takes the first turn.
- **Deployment:** "Auto-place" sets both armies up in their zones. "Place by hand" has the sides take turns
  setting up one unit at a time (the side taking the second turn first), each set-up checked against the
  core rules (in the zone, coherent, not on another model, out of Engagement Range). Drag a unit to place it,
  Shift-drag one model, and turn an oval with Q / E. The bot sets its own units up: long-range shooters first
  and back, melee units last and forward.
- **Before the battle:** leaders attached to their bodyguard units (they play as one unit), Infiltrators and Scouts
  (a scout move after deployment), and strategic reserves (units arrive from battle round 2, Deep Strike anywhere more
  than 8" from the enemy).
- **Replays and saves:** a replay is the starting state plus every action, and it reproduces the game
  exactly. The saved replays in `tests/replays/` double as regression tests.

- **Several units per side:** every phase handles any number of units, and the bot plans across its whole army.
  On the Incursion scenario it weighs units by their points and plays for the points result.
  - **Teamwork:** the bot fights as an army. Each turn an army plan looks for enemy units that two or three
    of its units beat together where each alone would lose, and puts them in a group on that target. The group
    moves up together, waiting at the edge of the target's reach for its slower members. Its units shoot the
    group's target first and finish off wounded units rather than spread their fire, and a unit charges in where a
    partner is already fighting. With one unit a side nothing changes.
  - **Objectives:** on a mission the bot plays for the areas. Its army plan sends the units that no group needs to
    hold, take or contest an area, choosing the cheapest units with enough OC. Moves count the VP they deny the enemy
    at the end of the bot's turn and the VP they hold through the enemy's turn.
  - **Cover:** on terrain the bot judges each move by what terrain does to the shots. It counts which enemies its
    models could see from where they end, the cover its targets have, and the cover and line of sight it has itself
    against the enemy's reply. Its infantry moves into terrain areas and hides in ruins. Its monsters go round walls
    they can't cross, and in hand deployment its infantry sets up in cover where it can.
  - **Tuning switches:** more terrain and objective play is built in but off by default, because none of it won more
    games when measured (D-092): terrain in the army plan and the shooting aim, holding fire to stay hidden, and the
    objectives in charges, pile-ins and consolidations. The arena's `--weights` switches them on
    (`docs/dev/bot_arena.md`).

**The core rules are finished** (the roadmap's Phase 1, M99–M117): every core ability, weapon ability and stratagem is
in (Feel No Pain and Deadly Demise since M104, Stealth, Lone Operative and Fights First since M105, Scouts and
Infiltrators since M106, Leader and Support with attached units since M107, actions since M108, secured objectives since
M109, strategic reserves and Deep Strike since M110, transports and Firing Deck since M111, flying, Hover and surge moves
since M113, AIRCRAFT since M114, FRAME and Super-Heavy Walker since M115, Strike Force since M116, the app's Damaged since
M117; several of them no unit of ours has yet), and a test checks that every one of the 156 rule numbers has tests named
after it or a decision saying why not (M117).

**The mission system is finished** (the roadmap's Phase 2, M118–M134): missions as data (actions, a scoring language,
card rules), the 25 primary and 18 secondary cards, force dispositions and the matrix, the mission sequence, the 45
layouts, the client's Mission panel and a bot that plays the cards.

**Not yet:** terrain heights (floors, climbing, Plunging Fire), any army beyond the two factions (the roadmap's Phase 3,
next), and unit, faction and detachment abilities (Phase 4). `PLAN.md` lists what comes next.

## Building from source

The build needs CMake 3.28 or newer and a C++20 compiler. CMake's `FetchContent` downloads the dependencies,
each pinned to an exact tag: raylib, Dear ImGui, rlImGui, nlohmann_json and GoogleTest.

**Windows** (Visual Studio 2026, using the presets):

```powershell
cmake --preset default
cmake --build --preset debug
ctest --preset debug
.\build\default\src\client_2d\Debug\wh40k_client_2d.exe
```

**Linux** (Ninja and GCC). raylib needs the X11 and GL development packages (libxrandr, libxinerama,
libxcursor, libxi and libgl1-mesa):

```bash
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/linux && (cd build/linux && ctest)
```

With ccache on `PATH` the Linux build compiles through it, and it links with lld when available; see
`docs/dev/compiler_cache.md`.

To package the game, run `powershell -ExecutionPolicy Bypass -File tools\package.ps1` on Windows. It writes
`VibeHammer.zip`. To publish a release, set the version in `CMakeLists.txt` and `src/core/version.cpp`,
add `docs/releases/vX.Y.Z.md`, and push the tag `vX.Y.Z`. The Release workflow then builds the zip, tests
it and publishes it.

Changes reach `main` only through pull requests. Codex reviews each one against the rules in `AGENTS.md`, and a pull
request merges once every review conversation is resolved.

## Repository layout

| Path | What it is |
|---|---|
| `src/core/` | `wh40k_core`: the headless rules engine (standard library and nlohmann_json only) |
| `src/client_2d/` | the raylib and Dear ImGui client; `logic/` holds its raylib-free code |
| `src/ai/` | `wh40k_ai`: the bot, plus `wh40k_bot_arena` for bot vs bot statistics |
| `tests/` | GoogleTest suites for core, client logic and the bot, plus the saved replays |
| `data/units/`, `data/catalogues/`, `data/scenarios/` | unit datasheets generated from BSData (one folder per catalogue; coverage in `docs/dev/coverage/datasheets.md`), what each catalogue offers with its roster data (`docs/dev/coverage/roster_data.md`), and the scenarios |
| `data/bsdata/` | BSData's catalogues at the pinned commit, which the fetch tool reads (GW copyright) |
| `data/factions.json`, `data/armies/` | the custom battles' factions and their stock army lists |
| `data/deployments/`, `data/missions/` | the mission pack's deployment maps, the mission files, the matrix and the primary and secondary cards |
| `data/layouts/` | the mission pack's 45 layouts: battlefield, objectives and terrain |
| `docs/decisions.md`, `docs/decisions/` | index of the rule interpretations and design decisions (D-001 ...), one file each, cited in code |
| `docs/rules/` | the core rules text the engine follows (GW copyright; see below) |
| `docs/datasheets/` | the two army rosters behind the Incursion scenario (GW copyright; see below) |
| `docs/dev/` | developer reference: replays, client flags, the bot arena, packaging and data regeneration |
| `PLAN.md`, `docs/plan_archive.md` | the milestone plan (current and upcoming), and the finished milestones |
| `CLAUDE.md` | the architecture and conventions |
| `AGENTS.md` | the review rules Codex applies to pull requests |

## Rules text and copyright

Warhammer 40,000 and its rules are © Games Workshop. VibeHammer is an unofficial fan project and is not
endorsed by Games Workshop. `docs/rules/` and `docs/datasheets/` hold Games Workshop's copyrighted text and
are kept for development.
