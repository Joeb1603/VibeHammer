# Packaging, releases and regenerating source material

Moved verbatim from `CLAUDE.md` in M84. `CLAUDE.md` keeps a pointer here; read this file when the task needs it.

## Packaging and releases

- To send the game to someone: `powershell -ExecutionPolicy Bypass -File tools\package.ps1`. It builds Release,
  stages the exe, VC++ runtime DLLs, `data/` and `tests/replays/` with a README, smoke-tests the staged exe, and
  writes `VibeHammer.zip` in the repo root (gitignored). The staged `data/` includes `data/factions.json` and the
  stock lists in `data/armies/` (M72); the builder saves a player's lists in `armies/` next to the exe (gitignored
  as `/armies/` in the repo). The exe looks for `data/` next to itself first, then the source tree.
- To publish a GitHub release (M52, D-063): set the version in `CMakeLists.txt` and `src/core/version.cpp`, write
  `docs/releases/vX.Y.Z.md`, then push tag `vX.Y.Z` (or run the Release workflow by hand with that tag). Cloud
  sessions can't push tags (the git proxy refuses them): they start it with
  `gh api -X POST repos/{owner}/{repo}/actions/workflows/release.yml/dispatches -f ref=main -f "inputs[tag]=vX.Y.Z"`.
  The `Windows build` workflow runs on demand only (Actions minutes); the Release workflow builds and runs every test.
  `.github/workflows/release.yml` builds on Windows, runs ctest, packages and attaches
  `VibeHammer-vX.Y.Z-windows-x64.zip`.

## Regenerating source material

```powershell
python tools/extract_rules.py                # rebuild docs/rules/ from 11th-ed-core-rules.pdf
# M135 (D-137): every datasheet of every catalogue, the catalogue files and the coverage report (build first):
python tools/fetch_bsdata.py --all --checker build/linux/src/tools/wh40k_datasheet_check
python tools/fetch_bsdata.py "Imperium - Space Marines.json" "Intercessor Squad" data/units/imperium_space_marines/intercessor_squad.json --ref <sha>
python tools/fetch_bsdata.py "Tyranids.json" "Termagants" data/units/tyranids/termagants.json --ref <sha>
```

Since M135 (D-137) `--all` converts every datasheet every catalogue in `data/bsdata/catalogues/` offers (Legends and
unconditionally hidden entries excluded) into `data/units/<catalogue>/<datasheet>.json`, in the folder of the
catalogue that defines it (written once), lists what each catalogue offers in `data/catalogues/<catalogue>.json`, and
with `--checker` (the `wh40k_datasheet_check` executable, built with the project) writes the coverage report,
`docs/dev/coverage/datasheets.md` and `.json`; `D137_Datasheets` checks the files against it, so rerun it whenever a
datasheet or the loader changes. It reads the pin only, keeps a regenerated file's `fetched` date and removes files no
datasheet is written to any more. A conversion that fails is reported for its datasheet and the run goes on. The
single-datasheet form below still works (its output path is yours to give).

Since M137 (D-139) `--all` also writes each faction catalogue's roster data into its file (detachments, enhancements,
the Warlord rules, allies and their caps, the pairings a selection changes), the transport capacities into the
datasheet files, and, with or without `--checker`, the cross-check `docs/dev/coverage/roster_data.md` and `.json`
against `docs/gdmissions/` and `docs/wahapedia/` (read only); `D139_RosterData` checks the files against it.

The nine roster units (M59: Hive Tyrant, Genestealers, Tyrant Guard, Screamer-killer, Tyrannofex, Chaos Lord,
Legionaries, Chaos Terminator Squad, Havocs) come from the same tool and catalogues (D-070). Pass the BSData entry
name and the output file in the same way.

Each unit JSON records the BSData commit it came from in `source.commit` (all of them at `0f9035541630...` today). Pin to that sha unless you are deliberately updating the data.
The tool reads the catalogues from `data/bsdata/catalogues/`, committed to the repo: BSData's repos were removed after
a DMCA notice (2026-11-12), so `data/bsdata/source.json` names the commit and the mirror they were copied from, and
`--ref` must match its commit. To move to another commit, replace the catalogues and `source.json` together.
Pass `--fetched <YYYY-MM-DD>` to keep a file's existing `source.fetched` date when regenerating it. Since M71 the tool
also writes a `list_building` block (points by unit size, wargear slots, costs and limits, copy limits; D-079) for the
nine roster datasheets and Termagants. Since M103 (D-105) it applies an ability's name modifiers ("Deadly Demise D3")
and leaves out an ability BSData hides for the bare datasheet (the Genestealers' Stealth without Chameleonic); a
condition it can't evaluate is printed as a warning and the ability kept. Since M107 (D-109) it writes a leader's or
support's `"bodyguards"` (the datasheets it can lead, 19.01) from BSData's "Leading" / "Supporting" associations,
evaluated with no detachment chosen (the Chaos Lord: Chosen, Legionaries, Nemesis Claw, Red Corsairs Raiders; the Hive
Tyrant: Tyrant Guard). `python tools/test_fetch_bsdata.py` runs its unit tests (no download).
