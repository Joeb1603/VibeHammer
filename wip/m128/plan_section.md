## M128: the 18 secondary cards (D-130)

**Effort:** high (18 cards as data, a few additions to the scoring language for what they read, each row tested).
**Plan mode:** no (the batch above; the single-session run of 2026-12-04).
**Scope:** the batch's eleventh item. The 18 secondary mission cards of `docs/gdmissions/missions/secondary.md` as card
files (`data/missions/secondaries/`), the deck of `data/missions/mission_pack.json` with the Companion's 20 VP per Fixed
card; each card's rows tested, a Fixed card's Fixed and Tactical rows separately, and each WHEN DRAWN's conditions and
selections. What the cards read and the language (M121, M122) did not have: units by starting strength, CHARACTER
models and W; units embarked within a TRANSPORT on the battlefield or not destroyed; within X" of a battlefield edge and
pairs of opposite edges; objectives not controlled by a player; a tag about a unit within range of the tagged objective;
the CHARACTER models lost during the battle; a selection for each objective and one the opponent makes.
Not here: the client's hand and draws (M133), the bot's choices (M134).

**Rules:** `docs/gdmissions/missions/secondary.md` (the 18 cards), `docs/gdmissions/tournament_companion.md` (step 14's
caps, Card Terminology), the Rules Appendix (Starting Strength). Decisions: D-121, D-122, D-123, D-124, D-128, D-129.

**Design** (D-130 has the full text)
- *Files:* one card file per card in `data/missions/secondaries/` (structure only: names, numbers, conditions; Cleanse's
  and Plunder's actions are M120's definitions with an effect label of our own); `data/missions/mission_pack.json` names
  the deck in the site's order and `"fixed_card": 20`. The M126 fixture keeps M126's mission without a deck through
  frozen copies (`tests/data/missions/m126_matrix.json`, `m126_mission_pack.json`), so its replay plays as before.
- *Language:* units' `starting_strength_at_least`, `character`, `model_wounds_at_least`, `also` (`embarked`,
  `not_destroyed`) and `within_edge_in`; the set `opposite_edges` (`within_edge_in`, `one_not_within`); an objective
  filter's `not_controlled_by`; a tag's `about_within_range`; destroyed models' `during_battle`; a card rule's
  `opponent_selects` and `for_each_objective` (`SelectionDue::objective`, and `objective` on the `SelectCardItems`
  decision and answer, omitted when absent). Each is read strictly, written only when set, and checked by
  `check_scoring_data`.
- *Own decisions:* Assassination's Fixed "While this card is active" scored at the end of each turn; "all enemy
  CHARACTER models have been destroyed" needs one lost and none left anywhere; Forward Position's "each expansion
  objective" needs one; Burden of Trust's guard is a tag on the objective about the unit; Outflank's opposite edges are
  the west and east or the south and north edges.

**Acceptance**
- [x] **Files:** the 18 cards in the site's order, four that can be Fixed, the deck in a mission-pack game passing the
  data check, Cleanse's and Plunder's actions M120's. `D130_Files`.
- [x] **Cards:** every row of every card, Fixed and Tactical separately; every WHEN DRAWN's conditions and selections.
  `MC_<Card>`.
- [x] **Language:** each addition counted, read and written, and refused where it can't be read. `D130_Language`.
- [x] **Engine:** a selection made by the opponent, one for each objective, one of your units; a mandatory WHEN DRAWN
  redraw. `D130_Engine`.
- [x] **Byte for byte:** no existing replay or save changed (the M126 fixture frozen).
- [x] **Replay:** `m128_secondaries.json` (`D130_Replay`).
- [ ] **Full `ctest`** and the identity set: at the end of the run.

**Results** (D-130 has the details)
- `tests/m128_secondary_cards_test.cpp`: RESULTS_TESTS tests and the replay's generator.
- New replay `m128_secondaries.json` (format 8, scenario form, seed 128, RESULTS_STEPS steps: steps 5 and 6 with both
  players Tactical, the armies set up, the first turn, Side A's two draws from the 18 cards and the end of its Command
  phase; it stops as Side A's Movement phase starts).
- The milestone's tests and the replay tests pass (every older replay byte for byte); the full build, the full `ctest`
  and the identity set run at the end of the run.

**Open items**
- For the user: the own decisions marked in D-130.
