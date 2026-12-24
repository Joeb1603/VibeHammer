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
  The `Windows build` workflow checks every pull request and push to `main` (since 2026-12-24: every target and test,
  with Ninja, MSVC and a compiler cache; CLAUDE.md's "Build and test"); the Release workflow builds and runs every test
  again with the Visual Studio generator, as the zip ships.
  `.github/workflows/release.yml` builds on Windows, runs ctest, packages and attaches
  `VibeHammer-vX.Y.Z-windows-x64.zip`. Since v0.4.0 (2026-12-24) its jobs run side by side on their own runners: the
  client and the zip in one, and each test program (core with the Python tests, client, ai) built and run in its
  own; the release is published only once all of them pass (one runner building everything outgrew the 5-hour job
  limit). A new test program needs its own row in the `test` job's matrix, and its `_NOT_BUILT` placeholder added to
  the other rows' `exclude` (`windows.yml` needs no change: it builds every target and runs every test).

## Regenerating source material

```powershell
python tools/extract_rules.py                # rebuild docs/rules/ from 11th-ed-core-rules.pdf
# M135 (D-137): every datasheet of every catalogue, the catalogue files and the coverage report (build first):
python tools/fetch_bsdata.py --all --checker build/linux/src/tools/wh40k_datasheet_check
# M143 (D-145): move to a new catalogue set (a mirror or successor of BSData), regenerate, freeze, list the changes:
python tools/fetch_bsdata.py --swap <dir> --checker build/linux/src/tools/wh40k_datasheet_check
# M143 (D-145): the drift report against Wahapedia's latest export (downloaded into a scratch directory, not docs/):
python tools/fetch_wahapedia.py --out <scratch dir>
python tools/fetch_bsdata.py --drift <scratch dir>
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

**Corrections over BSData (M144, D-146).** `tools/bsdata_corrections.json` lists the few BSData values that are wrong
at the pin, each keyed by its BSData id with a readable `entry`, a `kind` (`weapon_keywords`, `drop_model`,
`enhancement_points`, `enhancement_upgrade`; M152's `enhancement_bearer`; M157's `datasheet_keywords`, a datasheet
entry's own category links by name, and `hidden_for_catalogues`, the primary catalogues a link's "hidden" modifier
names, D-163), `expect` (BSData's value it replaces), `value` and `sources` (each a
citation). `--all` applies each where it reads the entry, so the datasheets, catalogue files and both reports follow;
nothing under `data/` is hand-edited. A correction whose `expect` BSData no longer has (after a swap) is **stale**: not
applied, listed in both reports' "Corrections over BSData" table and in the swap's change list ("Corrections not
applied"). Then check the entry against its sources and remove the correction or update its `expect`. To add one, cite
at least one source and give BSData's current value as `expect`; `D146_Corrections` (the tool's tests) checks every
entry applies at the pin.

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

## Updating the data (M143, D-145)

BSData's repositories are gone (2026-11-12), so `data/bsdata/` stays at `0f90355` until a catalogue source exists (a
mirror of a later commit, or a successor project with the same format). When one does:

1. Lay the new set out as `data/bsdata/` is, in a directory outside the repo: `source.json` (`"commit"`: the new
   commit's sha; `"repo"`, `"copied_from"`, `"fetched"` as today's) and `catalogues/` with every catalogue file and the
   game system (`Warhammer 40,000.json`), named as BSData names them.
2. Build (`wh40k_datasheet_check` is needed for the coverage report and the stock lists' checks), then run
   `python tools/fetch_bsdata.py --swap <dir> --checker build/linux/src/tools/wh40k_datasheet_check`. It refuses, and
   changes nothing, when the directory isn't laid out so, has no game system or holds the commit already held. Then:
   - **Frozen copies (D-145).** Every datasheet or catalogue file an older file names (the JSON files under `data/` and
     `tests/data/` outside `data/units/`, `data/catalogues/`, `data/bsdata/` and `data/frozen/`: the scenarios, the
     army lists, `data/factions.json`, the test fixtures), with each such catalogue's own datasheets, is copied to
     `data/frozen/<old commit, 12 characters>/units/...` or `.../catalogues/...`, and the older files are rewritten to
     name the copies (each path string exactly; nothing else in them changes). The scenarios, the replays' fixtures,
     the stock lists, D-079's two factions and the identity set keep playing the old data.
   - **Regeneration.** The new set replaces `data/bsdata/` and `--all` runs (datasheets, catalogue files, the roster
     report, the coverage report; a catalogue the set no longer has loses its file).
   - **The stock lists' checks.** Each `data/armies/` list is checked on the new data (`army_problems`) before it is
     rewritten; a list made illegal is reported in the change list, not changed.
   - **Corrections (D-146).** A correction stale at the new set is named in the change list and not applied (above).
   - **The change list,** `docs/dev/data_changes/<date>_<new commit, 7>.md` and `.json`: datasheets added, removed and
     renamed (by BSData id), each changed datasheet's points, profiles, keywords and abilities (and the names of other
     fields that changed), detachments (DP, dispositions) and enhancements (points) added, removed and changed, the
     stock lists' problems, the frozen files and the older files rewritten.
3. Run the full `ctest`. `D137_Datasheets` and `D139_RosterData` read the regenerated reports; a test that makes a
   claim about a live datasheet (by its `data/units/` path) reads the new data, so a failure there is a change the
   change list names: update the claim on purpose (never weaken it), or point the test at the frozen copy.
4. Check the identity set (`docs/dev/bot_arena.md`) against the binary before the swap: it must be identical (the
   frozen copies hold its data). `package.ps1` stages `data/frozen/` when it exists.
5. Moving D-079's two factions and the stock lists to the new data is a separate, deliberate step (a milestone): point
   `data/factions.json` and the lists back at live paths (`unfreeze_paths` in the tool reads a frozen path as the live
   one), fix what the change list reported, and re-pin the identity set. Until then the builder's Chaos Space Marines
   and Tyranids are those of the old pin (D-145); every other faction is the new data.
6. Refresh `docs/wahapedia/` with the swap (`tools/fetch_wahapedia.py`), so the cross-checks of the reports and the
   pin move together, and regenerate the drift report.

**The drift report** (`docs/dev/coverage/drift.md` and `.json`) lists what changed in Wahapedia's data between the
export the cross-checks read (`docs/wahapedia/`, the baseline closest to the pin) and the latest one: points by unit
size, datasheets added and removed (non-Legends), matched-play detachments (DP, dispositions) and the chapter DP
overrides, and enhancements (points), each with our value at the pin. It is regenerated by the two commands above; the
latest export is downloaded into a scratch directory and never committed until a swap refreshes `docs/wahapedia/`
(D-145). `D145_Drift` tests its readers on synthetic exports.
