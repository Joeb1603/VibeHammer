# VibeHammer: notes for Codex

`CLAUDE.md` is this repository's guide for coding agents: read it for the architecture, the conventions and the rules
workflow. Pull requests here are opened by Claude Code and reviewed by Codex. Every review comment becomes a conversation
that must be resolved before the pull request merges, so flag what matters and say why.

## Before merging into `main`

- Push changes only to a feature branch and open a PR against `main`. Keep the existing automatic GitHub Codex review and resolve its review conversations.
- Before merging, review the exact latest PR commit with GPT-6.2 Sol. In a clean checkout of that commit, signed in to Codex with ChatGPT (not an API key), run:

  ```sh
  git fetch origin main
  codex review -c 'review_model="gpt-6.2-sol"' --base origin/main
  ```

- Record the model and reviewed commit SHA on the PR. Address blocking findings and rerun if the head changes. The built-in GitHub review does not count as the Sol pass unless it identifies both Sol and the reviewed head. If Sol or the ChatGPT sign-in is unavailable, leave the PR open and tell the maintainer rather than falling back to a different model or an API key.
- Don't enable auto-merge for an agent-managed PR. Merge only when the reviews are resolved and GitHub still reports the reviewed head SHA. With GitHub CLI, use `gh pr merge <PR> --rebase --match-head-commit <reviewed-SHA>`.

## Code Review Rules

Flag as P1:

- Game logic that is not deterministic: `std::rand`, `std::random_device`, wall-clock time, unordered-container
  iteration order or pointer values in `src/core/`, or randomness not drawn from a `DiceSource`.
- A new `GameState` field (or a field of a type it holds) missing from `operator==` or the JSON round trip
  (`to_json` / `from_json`), or without a round-trip test.
- The library split broken: `wh40k_core`, `wh40k_client_logic` or `wh40k_ai` including raylib, ImGui, Windows or other
  OS headers; the client changing a `GameState` other than through `GameSession::submit`; the bot calling
  `apply_action` outside `src/ai/simulator.cpp`.
- Rules code comparing raw floats instead of the `geometry/` helpers and their `EPS_MM` tolerance.
- A test skipped, deleted or weakened, or an existing file under `tests/replays/` changed.
- Code MSVC (`/W4 /WX /permissive-`) rejects although GCC accepts it: shadowed locals, unused parameters (generic
  lambdas included), narrowing conversions, ambiguous overloads (nlohmann JSON compared with `std::string_view`), a
  pointer or reference into a temporary.
- Hand edits to generated files: `data/units/**`, `data/catalogues/*.json`, `docs/dev/coverage/*`.
- Code that contradicts the rule text in `docs/rules/` or the decision file (`docs/decisions/D-NNN.md`) it cites.

Also check that new rules code and tests cite their rule number (`NN.NN`, tests named like `R05_04_...`) or decision
(`D-NNN`), and that a weapon or unit ability the engine doesn't implement is refused with a cited reason, never ignored.

Don't flag the interpretations recorded in `docs/decisions/` (they are the user's rulings), the length of `CLAUDE.md`'s
summary, or the verbatim third-party text in `docs/rules/`, `docs/gdmissions/`, `docs/wahapedia/` and
`docs/datasheets/`.
