#pragma once

// Look A (D-190): the head-to-head between one of your units and an enemy unit, shown while one is selected and the
// other hovered: what each does to the other shooting from where they stand, and in a charge either way, with a
// verdict on which trade pays. The numbers come from a forecaster the client is given (the client exe's is the bot's
// exact odds, wh40k_ai's `head_to_head`: core's own roll functions, the records in play), as D-160's attack forecast;
// this library only words them, so it stays free of the bot (D-024, D-054). No raylib.

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/state/game_state.hpp"

namespace wh40k::client {

// What one unit is expected to do to the other in one exchange.
struct Exchange {
    bool possible = false;          // false: no weapon reaches (out of range, or no melee weapon)
    double models_destroyed = 0.0;
    double damage = 0.0;            // wounds the target is expected to lose (excess damage lost, 05.04)
    int target_models = 0;          // models in the target now
    int target_wounds = 0;          // wounds left in the target now
    double value = 0.0;             // what that loss is worth: points when both units have them, else a share of 100
    friend bool operator==(const Exchange&, const Exchange&) = default;
};

struct HeadToHead {
    core::UnitId yours;
    core::UnitId theirs;
    float distance_mm = 0.0f;  // edge to edge, now
    // Shooting from where they stand, each as if it hadn't moved (24.16 [HEAVY] applies), every weapon in range now.
    Exchange you_shoot;
    Exchange they_shoot;
    // A charge by your unit: it fights first (12.04), then their survivors fight back.
    Exchange you_charge;
    Exchange they_hit_back;
    // A charge by theirs: they fight first, then your survivors fight back.
    Exchange they_charge;
    Exchange you_hit_back;
    friend bool operator==(const HeadToHead&, const HeadToHead&) = default;
};

using HeadToHeadForecaster =
    std::function<std::optional<HeadToHead>(const core::GameState&, core::UnitId yours, core::UnitId theirs)>;

// The verdict: "Shoot them, don't charge", "Charge them", "Keep your distance", or "Neither can hurt the other from
// here", from the net value of each trade (theirs lost less yours lost) when your unit chooses it.
[[nodiscard]] std::string head_to_head_verdict(const HeadToHead& h);

// The lines: "Shooting: you kill 3.1 of 10; they kill 0.4 of 5", "You charge: you kill 2.0 of 10; they kill 1.0 of 5
// back" and "They charge: ...", with "nothing in reach" (or "can't hit back") where no weapon reaches, and the wounds
// where a model has more than one.
[[nodiscard]] std::vector<std::string> head_to_head_lines(const HeadToHead& h);

// Look A (D-190, part 5): a datasheet's rough scores out of 10, from the bot's odds against three typical units (D-190
// section 12). Shooting and Melee: the share of a typical target's wounds the unit is expected to take in one round,
// averaged over the three, times 10. Toughness: 10 times the share of the unit's wounds left after one round from each
// of three typical attackers, averaged. A rough guide: the head-to-head is the forecast for two real units.
struct UnitScores {
    std::optional<int> shooting;  // nullopt: no ranged weapon
    std::optional<int> melee;     // nullopt: no melee weapon
    int toughness = 0;
    friend bool operator==(const UnitScores&, const UnitScores&) = default;
};
using UnitScorer = std::function<std::optional<UnitScores>(const core::Unit&)>;

// "Shooting 4/10 · Melee 2/10 · Toughness 6/10" ("Shooting -" without a ranged weapon).
[[nodiscard]] std::string unit_scores_line(const UnitScores& s);
// What the scores measure, for the line's hover.
[[nodiscard]] std::string unit_scores_explained();

}  // namespace wh40k::client
