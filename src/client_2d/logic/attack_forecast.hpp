#pragma once

// D-160 (the playtest feedback of 2026-12-12, item 7): help picking the right weapon for the target. The expected
// outcome of a weapon choice at its target (hits, wounds, damage and models destroyed), worded for the shot and fight
// menus and the target tooltip. The numbers come from a forecaster the client is given (the client exe's is the bot's
// odds, wh40k_ai's `forecast_attack`: exact expectations from core's own roll functions); this library only words them,
// so it stays free of the bot (D-024, D-054). No raylib.

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/model/weapon.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::client {

struct AttackForecast {
    core::UnitId target;
    double attack_dice = 0.0;
    double hits = 0.0;
    double wounds = 0.0;
    double unsaved = 0.0;           // attacks that get past the save (or none is made)
    double damage = 0.0;            // wounds the target is expected to lose (excess damage lost, 05.04)
    double models_destroyed = 0.0;
    int target_models = 0;          // models in the target now
    int target_wounds = 0;          // wounds left in the target now
    friend bool operator==(const AttackForecast&, const AttackForecast&) = default;
};

// The expected outcome of a Shoot or Fight action at each of its targets (empty for anything else).
using AttackForecaster = std::function<std::vector<AttackForecast>(const core::GameState&, const core::GameAction&)>;

// M211b (D-244): every unit a Shoot that fires the Deathstrike's missile hits (D-240: [PLASMA WARHEAD]'s attacks are made
// against each unit within 6" of its marker, though the declaration names one), by whose it is, from the action's
// forecasts. Its own side's are a loss, never targets. Both empty for any other action.
struct MissileHits {
    std::vector<AttackForecast> enemies;
    std::vector<AttackForecast> own;
    friend bool operator==(const MissileHits&, const MissileHits&) = default;
};
[[nodiscard]] MissileHits missile_hits(const core::GameState& state, const core::GameAction& action,
                                       const std::vector<AttackForecast>& forecasts);

// The forecast's line: "Expected: 6.7 hits, 2.2 unsaved, 1.1 of 10 models destroyed (2.2 of 10 wounds)".
[[nodiscard]] std::string forecast_text(const AttackForecast& f);
// The short form for a tooltip: "1.1 of 10 models (2.2 wounds)".
[[nodiscard]] std::string forecast_short(const AttackForecast& f);

// D-160: the best weapon choice at `target` among `choices` (Shoot or Fight actions, each the whole unit's), by models
// destroyed there and then damage: its index and forecast; nullopt when none reaches it. Never a missile that would hit its
// own side too (missile_hits, D-244).
struct BestChoice {
    std::size_t index = 0;
    AttackForecast forecast;
};
[[nodiscard]] std::optional<BestChoice> best_choice(const std::vector<core::GameAction>& choices, core::UnitId target,
                                                    const core::GameState& state, const AttackForecaster& forecaster);

// Look A part 10 (D-190): the shooting panel's "AGAINST <target>" block, as the mockups draw it: the target's name, its
// T as the wound rolls read it (05.02, 19.02), its first model's Sv (and invulnerable save) and W, the wounds and models
// it has left, and the VP its side's opponent would add by destroying it now (core's read-only destroy_value; 0 when
// nothing reads it). `kind` is the attacks' type, so Sv and InSv are read as the save rolls against them read them
// (M161, D-167: a record's save against ranged or melee attacks).
struct TargetPanelView {
    std::string name;
    int toughness = 0;
    int save = 0;                     // 0: none
    std::optional<int> invulnerable;
    int wounds = 0;                   // W
    int wounds_left = 0;              // in the whole unit
    int models = 0;
    int vp_if_destroyed = 0;
    friend bool operator==(const TargetPanelView&, const TargetPanelView&) = default;
};
[[nodiscard]] std::optional<TargetPanelView> target_panel_view(const core::GameState& state, core::UnitId target,
                                                               std::optional<core::UnitId> attacker,
                                                               std::optional<core::WeaponKind> kind = std::nullopt);

}  // namespace wh40k::client
