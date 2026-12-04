# Phase 2 drafts (work in progress, not built)

Saved when the single-session run paused on 2026-12-04. None of this is wired into the build.

- `m128/`: the 18 secondary cards (D-130): patch scripts (`patch_lang.py`, `patch_rules.py`, `patch_json.py`,
  `patch_engine.py`, `docs.py`), the card files, the test file and fixtures (`files/`), `D-130.md` and the PLAN section.
  Apply after M127 is finished: run the patch scripts from the repo root, then `docs.py`.
- `m129/patch_core.py`: a terrain objective of any convex shape (14.01; `ObjectiveArea::shape`, `"polygon_in"` on an
  objective). Still to do: `MoveReach::required_any_terrain` for Objective Consolidation, and the client's reach
  region and drop fix for it; the editor itself (`layout_editor` logic, a screen, `--layout-editor`, `--reference`).
- `layouts/extract.py`: a scratch measuring tool for the layout images (needs opencv-python-headless and scipy; not a
  repo dependency). Walls and obstacles come out well; baseplates still need checking by hand.
- `archive.py`: moves a finished milestone's PLAN.md section to docs/plan_archive.md.
