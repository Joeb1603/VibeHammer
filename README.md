# VibeHammer

**Warhammer 40,000 (11th edition) on your PC.** A deterministic C++20 rules engine that follows the core rules to the
letter, with a 2D top-down client for Windows. Play hotseat, against the bot, or watch two bots fight it out, on the
real mission pack or a mission of our own.

![A mission-pack game: Chaos Space Marines (blue) against Tyranids (red), battle round 3, units in two ranks](docs/images/mission_pack_game.png)

- **The full core rules**: every phase, every core ability, weapon ability and stratagem, checked rule by rule.
- **The mission pack**: 5 force dispositions, 25 primary and 18 secondary mission cards, all 45 layouts.
- **Any army**: build a list for any of the 36 factions, or import one from New Recruit or BattleScribe.
- **Army rules as data**: Chaos Space Marines and Tyranids play with all their own rules, and Space Marines with many
  of their detachments, chapters included.
- **A bot that plays the mission** and never cheats.

## Download and play

1. Get the zip from the [latest release](https://github.com/Joeb1603/VibeHammer/releases/latest)
   (`VibeHammer-vX.Y.Z-windows-x64.zip`) and unzip the whole folder.
2. Run `VibeHammer.exe`. If SmartScreen warns you, click **More info**, then **Run anyway**.

This README describes `main`, which can be ahead of the latest release: the release notes say what a release has,
and anything newer needs a [build from source](#building-from-source).

| Mode | What it does |
|---|---|
| **Play hotseat** | Two players share the computer |
| **Play vs bot** | Pick your side, the bot plays the other |
| **Watch bot vs bot** | Pause (P), step (N) and set the bot's speed |
| **Custom battle...** | The army builder: your own lists, the mission pack, hand deployment |
| **Continue saved game** / **Watch a replay** | Every game can be saved and replayed exactly |

<img src="docs/images/start_screen.png" alt="The start screen" width="640">

## How a game plays

The **action panel** on the right always says whose decision it is and what it is. Click the board to pick units,
targets and casualties, and drag models to move them. Every move, charge and set-up is checked as you make it, and an
illegal one tells you which rule it breaks.

| Control | Does |
|---|---|
| Left-click a unit | Its menu of what it can do now; pick targets and casualties |
| Left-drag a model / Shift + left-drag | Move its whole unit / move one model on its own |
| Left-drag on the board | Measure a distance |
| Right-click a unit | Its datasheet |
| Right-drag, mouse wheel, F | Pan, zoom, fit the board to the window |
| Q / E, Shift + wheel | Turn a dragged oval base 15° / 5° |
| Enter or Space, Esc | The action bar's first button (or roll), cancel |
| Ctrl+Z, Ctrl+S, L | Undo, save, the log in its own window |
| P / N / + / - | Against the bot: pause, one step, faster, slower |
| F1 | Every control |

**Dice.** You make your own rolls: each one waits for you to press **Roll** (with "Show dice pop-ups" on, the default), and the card shows what you need and why
(BS or WS, modifiers, the wound table). Right after a roll you are offered any stratagem that fits, such as Command
Re-roll on a single die.

![A hit roll's card: the modifiers, the dice and the Command Re-roll offer](docs/images/hit_roll_card.png)

**Stratagems.** Both sides gain CP each Command phase. The game asks you when one can be used, in your turn or your
opponent's (Fire Overwatch, Heroic Intervention, Counteroffensive, ...), and the stratagem drawer (press **S**, or click
the CP in the top bar) lists every one your army has: usable now, later this turn or not this turn. Auras are drawn on
the board.

![The stratagem drawer and the Tyranids' Synapse auras](docs/images/stratagems_and_auras.png)

**Datasheets.** Right-click a unit (or press its **Datasheet** button) for its profiles, weapons and abilities. Each rule says whether the engine
applies it, and hovering a keyword explains it.

<img src="docs/images/datasheet.png" alt="A datasheet window: Legionaries" width="640">

The **log** cites the rule behind each step and opens in its own window. The left column has each army on a tab, the
mission and the battle's score.

## The mission pack

In **Custom battle...**, choose **Mission pack** on the Mission row, a force disposition for each side and one of the
matchup's three layouts.

- **Force dispositions**: Take and Hold, Purge the Foe, Reconnaissance, Priority Assets, Disruption. The pairing gives
  each side its primary mission card.
- **Secondaries**: Tactical (two cards drawn each Command phase, swapped or discarded for CP) or two Fixed cards,
  chosen in secret and revealed together.
- **The sequence**: a roll-off for Attacker and Defender, the Defender sets up first, a roll-off for the first turn,
  five battle rounds, most VP wins.
- **Mission actions** (Sabotage, Cleanse, Sensor Sweep, ...) and the cards' operation markers and tags, on the board.
- **The Mission panel** shows both primaries and every secondary with its VP per round, and what each card would score
  if the turn ended now.

For a quicker game, the start screen's two scenarios play a smaller mission of our own on a 44" x 60" battlefield:
three objectives scored in VP. **Incursion terrain** (the default) has a ruin in the centre and cover across the
board; **Incursion objectives** is the same battle without terrain, on objective markers.

## Armies

![The army builder on the mission pack](docs/images/army_builder.png)

- **Any faction**: 36 faction catalogues (the Space Marine chapters under Space Marines), 1,003 datasheets that load,
  at Incursion (1,000 points) or Strike Force (2,000).
- **Real list building**: detachments, force dispositions, the Warlord, enhancements, unit sizes, wargear and their
  limits, Marks of Chaos, leaders attached to their bodyguards, transports and strategic reserves, all checked
  against the muster rules. Anything the engine can't play yet is greyed out with the reason.
- **Import** a roster exported from New Recruit or BattleScribe (`.ros`, `.rosz` or New Recruit's JSON;
  tested on synthetic exports so far, so please report one that fails).
- **Stock lists** for Chaos Space Marines and Tyranids at both sizes. The bot arena (`docs/dev/bot_arena.md`) also
  draws random legal armies of any faction.

**Army rules.** Every unit, detachment, enhancement and stratagem rule is shown in the game, and a rule only has an
effect once it is written up as a record the engine reads (`data/rules/`). So far:

| Faction | Army rules applied |
|---|---|
| Chaos Space Marines (with its allied units) | All of them |
| Tyranids | All of them |
| Space Marines | Gladius Task Force, the fifteen 1-DP detachments, and the twelve detachments of the Black Templars, Blood Angels, Dark Angels and Space Wolves; Combat Doctrines, the datasheet abilities, the other chapters' detachments and four rules of those above (Devout Push, Singular Will, Master of Wolves, Tactical Focus) are in progress |
| Everyone else | Mostly shown as text, marked "not applied" (the game says so before it starts); datasheets shared with the factions above, such as Chaos Daemons and Chaos Knights, keep their applied abilities |

The numbers for every faction are in `docs/dev/coverage/army_rules.md`. The **Army rules** checkbox on the start screen and in the builder turns them off for a core-rules-only game.

## The bot

- Plays only through the same validated actions a human uses, and never sees the game's future dice.
- Plans as an army: it groups units on targets they beat together, focuses fire and finishes off wounded units.
- Prefers to keep its units of five or more models in two ranks rather than one long line, out of combat.
- Plays the mission: it values each objective by the VP the cards in play give for it, holds and contests areas, uses
  cover and hides in ruins.
- Uses Command Re-roll and Fire Overwatch, and weighs faction stratagems and army rules by playing each option out on
  a scratch copy of the game and taking the best.
- With **Explain each of the bot's phases** on, a notice at the start of each of the bot's phases says what happens in
  it and what you may be asked to roll or decide.

## What's not in yet

- Terrain heights: floors, climbing and Plunging Fire's height clause (terrain is 2D footprints).
- Army rules beyond Chaos Space Marines, Tyranids and part of Space Marines (in progress, faction by faction).
- The bot takes the first option for its secondary missions.
- The client has been checked by tests and screenshots more than by long games played by mouse: please report
  anything that doesn't work or feels clumsy.

`PLAN.md` has the milestone plan and `docs/roadmap.md` the long-range map.

## Building from source

Needs CMake 3.28+ and a C++20 compiler. `FetchContent` downloads the pinned dependencies: raylib, Dear ImGui, rlImGui,
nlohmann_json and GoogleTest.

**Windows** (Visual Studio 2026):

```powershell
cmake --preset default
cmake --build --preset debug
ctest --preset debug
.\build\default\src\client_2d\Debug\wh40k_client_2d.exe
```

**Linux** (Ninja and GCC; raylib needs the X11 and GL dev packages: libxrandr, libxinerama, libxcursor, libxi,
libgl1-mesa):

```bash
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build/linux && (cd build/linux && ctest)
```

The Linux build uses ccache and lld when they are there (`docs/dev/compiler_cache.md`).

| For | See |
|---|---|
| Packaging and releases (`tools\package.ps1`, a `vX.Y.Z` tag) | `docs/dev/release_and_data.md` |
| The client's command-line flags (screenshots, `--layout-editor`) | `docs/dev/client_flags.md` |
| The bot arena (bot vs bot statistics) | `docs/dev/bot_arena.md` |
| The bot's test scenarios (set positions against a hard-coded opponent, for tuning it) | `docs/dev/bot_scenarios.md` |
| Saved replays as regression tests | `docs/dev/replays.md` |

## How it's built

- **The engine is the rules.** `wh40k_core` is a headless library: every action is validated with rule-cited reasons
  before it is applied, all randomness goes through a seeded dice source, and a game is a plain value that saves,
  loads and replays exactly. The client and the bot can only submit actions.
- **The rules text is the source of truth.** Every mechanic is implemented from the 11th edition core rules
  (`docs/rules/`), cited by rule number in code and tests; each interpretation is a decision file (`docs/decisions/`).
  Each of the 156 rule numbers has tests named after it, or a decision saying why not.
- **Data, not code.** Datasheets and rosters come from BSData (`tools/fetch_bsdata.py`), missions and layouts are
  data files, and army rules are hand-written records over a shared vocabulary.
- **Reviewed changes.** Work is done milestone by milestone with Claude Code; every pull request is reviewed by Codex
  (`AGENTS.md`) before it merges into `main`.

| Path | What it is |
|---|---|
| `src/core/` | the rules engine (standard library and nlohmann_json only) |
| `src/client_2d/` | the raylib and Dear ImGui client; `logic/` is its raylib-free part |
| `src/ai/` | the bot and the bot arena |
| `tests/` | GoogleTest suites for the engine, the client logic and the bot, plus saved replays |
| `data/units/`, `data/catalogues/`, `data/bsdata/` | datasheets and roster data generated from BSData |
| `data/rules/` | the army rules' records |
| `data/missions/`, `data/layouts/`, `data/deployments/` | the mission pack: cards, matrix, layouts, deployment maps |
| `data/scenarios/`, `data/armies/` | the built-in scenarios and stock army lists |
| `docs/rules/`, `docs/decisions/` | the core rules text, and the interpretations and design decisions |
| `docs/dev/` | developer reference, coverage reports and batch reviews |
| `PLAN.md`, `CLAUDE.md`, `AGENTS.md` | the plan, the architecture and conventions, the review rules |

## Copyright

Warhammer 40,000 and its rules are © Games Workshop. VibeHammer is an unofficial fan project, not endorsed by Games
Workshop. `docs/rules/`, `docs/datasheets/`, `docs/gdmissions/`, `docs/wahapedia/` and `data/bsdata/` hold Games
Workshop's copyrighted text (some through third-party transcriptions) and are kept for development.
