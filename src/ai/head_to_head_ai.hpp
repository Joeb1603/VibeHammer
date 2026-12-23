#pragma once

// Look A (D-190): the client's head-to-head forecaster (client::HeadToHeadForecaster), from the bot's exact odds
// (analysis::unit_ranged_volley / unit_melee_volley and expected_outcome: core's own roll functions, D-054), with the
// army rules' records in play read as the bot reads them (records_view, D-156). Read-only: it never changes the state,
// and it uses no dice.
//
// Shooting is from where the units stand now: each model's best usable ranged weapons in range of the other unit at
// their edge-to-edge distance, as if it hadn't moved ([HEAVY] applies), with no cover and every model seeing the target
// (the bot's hypothesis, analysis::ShotContext's defaults). A charge: the charging unit's every model fights with its
// best melee weapon (D-021), first (12.04); the other unit's survivors fight back, its expected losses taken off in
// proportion (Fights First and the like aren't priced). A charge 23.04 forbids (by an AIRCRAFT unit, or at one by a
// unit that can't FLY) is not possible, nor its fighting back.

#include <optional>

#include "core/state/game_state.hpp"
#include "head_to_head.hpp"  // client logic: HeadToHead

namespace wh40k::ai {

// nullopt when either unit isn't on the battlefield or both are on one side.
[[nodiscard]] std::optional<client::HeadToHead> head_to_head(const core::GameState& state, core::UnitId yours,
                                                             core::UnitId theirs);

// Look A (D-190, part 5): the unit's rough scores (client::UnitScores) against three typical units built here (D-190
// section 12), from its datasheet values (no records: a rough guide). nullopt for a unit without models.
[[nodiscard]] std::optional<client::UnitScores> unit_scores(const core::Unit& unit);

}  // namespace wh40k::ai
