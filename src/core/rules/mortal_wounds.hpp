#pragma once

#include <span>
#include <vector>

#include "core/dice/dice.hpp"
#include "core/model/unit.hpp"
#include "core/rules/attack_sequence.hpp"  // DamageResult, ModelChooser
#include "core/types/ids.hpp"

namespace wh40k::core {

// ---- 06.02 Mortal Wounds ----

// 06.02 Select Model, first instruction that applies:
//  1. non-CHARACTER models that have lost wounds;  2. otherwise non-CHARACTER models;
//  3. otherwise wounded CHARACTER models;          4. otherwise CHARACTER models.
// The controlling player chooses among the returned models. Empty if the unit has no models.
[[nodiscard]] std::vector<ModelId> mortal_wound_candidates(const Unit& unit);

struct MortalWoundsResult {
    std::vector<DamageResult> steps;  // one per mortal wound inflicted
    int models_destroyed = 0;
    int not_inflicted = 0;  // mortal wounds left when the unit was destroyed
    friend bool operator==(const MortalWoundsResult&, const MortalWoundsResult&) = default;
};

// 06.02: resolves `count` mortal wounds one at a time (each: select a model, it loses 1 wound) until
// all are inflicted or the unit is destroyed. `choose` is called only when there is more than one
// candidate (the controlling player's choice; M5 makes it a PendingDecision), or for every wound when
// `ask_when_forced` (D-051's preview, which follows each step).
// M104 (D-106): with Feel No Pain (24.12) each mortal wound's D6 comes from `fnp` (wounds = 1), in order.
// M148 (D-150): `psychic` when a psychic ability inflicts them (22.03: each wound lost is a psychic attack).
[[nodiscard]] MortalWoundsResult inflict_mortal_wounds(Unit& unit, int count, const ModelChooser& choose,
                                                       bool ask_when_forced = false, const FeelNoPainRoller& fnp = {},
                                                       bool psychic = false, const FeelNoPainOf& fnp_of = {});

// ---- 06.03 Hazard Rolls ----

struct HazardRolls {
    std::vector<int> rolls;
    int failures = 0;       // results of 1-2
    int mortal_wounds = 0;  // 1 per failure, or 3 if every model in the unit is a MONSTER/VEHICLE
    friend bool operator==(const HazardRolls&, const HazardRolls&) = default;
};

// 06.03: makes `count` hazard rolls simultaneously. The caller inflicts the mortal wounds (06.02).
[[nodiscard]] HazardRolls make_hazard_rolls(DiceSource& dice, const Unit& unit, int count);
// D-096 (M95): the results of hazard-roll dice already rolled for `unit` (06.03), as make_hazard_rolls judges them.
[[nodiscard]] HazardRolls judge_hazard_rolls(const Unit& unit, std::span<const int> faces);
// M160 (D-166, M6): the same with `modifier` added to each roll (a Desperate Escape test's: "subtract 1 from each of
// those Desperate Escape tests"); a modified 1-2 fails (own decision: no unmodified result is special).
[[nodiscard]] HazardRolls judge_hazard_rolls(const Unit& unit, std::span<const int> faces, int modifier);
// M174b (D-189, RR1): each die with its own modifier (`modifiers[i]` for `faces[i]`; 0 past its end): a record's "+1 to
// hazard rolls made for its X weapons", one roll per [HAZARDOUS] weapon selected.
[[nodiscard]] HazardRolls judge_hazard_rolls_each(const Unit& unit, std::span<const int> faces,
                                                  std::span<const int> modifiers);

}  // namespace wh40k::core
