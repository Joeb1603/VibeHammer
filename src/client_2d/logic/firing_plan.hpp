#pragma once

// D-190 part 29, the mockups' "FIRING PLAN - BEFORE YOU FIRE": where each weapon of a unit about to shoot fires, over the
// per-model plan the player edits (ShotPlan, D-031): a row per weapon with its target and the others it can pick, why one
// fires elsewhere or not at all, and what goes at each target. Words and lists only: the options are core's
// (shot_options), and so is why a target can't be picked (visibility_problem, shot_problems). No raylib.

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/rules/terrain.hpp"
#include "core/state/game_state.hpp"
#include "shot_plan.hpp"

namespace wh40k::client {

struct FiringOption {
    std::string label;                         // "Tyrannofex 5", with the profile when the weapon has several
    core::UnitId target;
    std::vector<core::ShotDeclaration> shots;  // one for each of the row's weapons that can
    bool chosen = false;                       // every one of them fires so now
    friend bool operator==(const FiringOption&, const FiringOption&) = default;
};

struct FiringWeapon {
    core::ModelId model;
    std::size_t weapon_index = 0;
    friend bool operator==(const FiringWeapon&, const FiringWeapon&) = default;
};

struct FiringRow {
    std::vector<int> numbers;           // the models' places in their unit, from 1: the tags on the board
    std::vector<FiringWeapon> weapons;  // one, or in the whole unit's view all that fire alike
    std::string name;                   // "Havoc lascannon", "Plasma gun - standard"
    std::string stats;                  // profile_stats
    std::string why;                    // "can't see Tyrannofex 5", "out of range of ...", "not with its other weapons"
    std::string reason;                 // the engine's whole reason, for the hover; can be empty
    std::optional<core::UnitId> target;
    bool elsewhere = false;             // fires at another unit than the one aimed at
    bool switched = false;              // ... because it can't fire at that one, not by the player's choice
    std::vector<FiringOption> options;  // empty: nothing it can shoot
    friend bool operator==(const FiringRow&, const FiringRow&) = default;
};

struct FiringTarget {
    core::UnitId unit;
    bool aimed = false;  // the unit the player picked
    std::string what;    // "3 Havoc lascannon, 1 Plasma gun"
    friend bool operator==(const FiringTarget&, const FiringTarget&) = default;
};

struct FiringPlanView {
    std::optional<core::UnitId> aimed;
    std::vector<FiringRow> rows;        // in unit order; the whole unit's view merges the weapons that fire alike
    std::vector<FiringTarget> targets;  // the one aimed at first
    std::string note_title;             // "1 weapon fires at a different target." Empty: every weapon fires as aimed
    std::string note;                   // why, and what to do
    friend bool operator==(const FiringPlanView&, const FiringPlanView&) = default;
};

// `whole_unit`: the weapons that fire alike share a row.
[[nodiscard]] FiringPlanView firing_plan_view(const core::GameState& state, const ShotPlan& plan, bool whole_unit);

// The row's weapons at `option` (those that can), or holding fire (nullopt).
void set_firing_row(ShotPlan& plan, const FiringRow& row, const std::optional<FiringOption>& option);

// The row to look at first: one that fires elsewhere, else the first that fires (0 when none does).
[[nodiscard]] std::size_t first_firing_row(const FiringPlanView& view);
// The row `weapon` is in (0 when it is in none).
[[nodiscard]] std::size_t firing_row_of(const FiringPlanView& view, const FiringWeapon& weapon);
// The next row after `row` with something to choose, round to the first (Tab).
[[nodiscard]] std::size_t next_firing_row(const FiringPlanView& view, std::size_t row);

// Where the line from a model towards the closest model of `target` meets the terrain that hides the target from it
// (13.10, 13.11): the mockups' dashed line and its cross at the wall. nullopt when terrain isn't why it can't see it.
[[nodiscard]] std::optional<core::SightLine> blocked_sight(const core::GameState& state, core::ModelId model,
                                                           core::UnitId target);

}  // namespace wh40k::client
