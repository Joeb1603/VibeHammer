#pragma once

// M110 (D-112): the bot's strategic reserves (20). Whatever its keys, a bot brings its units in reserves in: in its Move
// Units step from battle round 2, once its units on the battlefield have moved, each unit in reserves makes an ingress
// move (20.04) to the best of a few candidate set-ups (core's propose_set_up_near towards each enemy unit, each objective
// area under a mission, the middle of each battlefield edge, and core's own proposal), each scored with the move score
// of a unit standing there (a scratch game where it has arrived, scored as Remain Stationary: its shooting this turn,
// its charge, the enemy's reply). It never waits in reserves when it can arrive (a unit left there is destroyed at the
// end of battle round 3). `rapid_ingress` (MoveWeights): 15.07 Rapid Ingress at the end of the enemy's Movement phase,
// on the unit whose best arrival scores highest, when that is above 0. Deterministic; legality only from the engine.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "analysis/odds.hpp"
#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

// The best ingress move (or 24.31 set-up) of `unit` (in strategic reserves), with its score; nullopt when no candidate
// is legal.
struct ArrivalPick {
    core::action::DeployUnit action;
    double value = 0.0;
    std::string why;
};
[[nodiscard]] std::optional<ArrivalPick> best_arrival(analysis::OddsCache& cache, const core::GameState& state,
                                                      core::UnitId unit, std::uint64_t seed, const MoveWeights& weights);

// The Move Units decision (09.02) once only units in strategic reserves are left to select (`legal` offers no move of a
// unit on the battlefield): the lowest-id one arrives at its best spot, or stays when it has none. Also answers 15.07's
// IngressMove decision.
[[nodiscard]] std::optional<PolicyResult> decide_arrival(analysis::OddsCache& cache, const core::GameState& state,
                                                         core::Side side, const std::vector<core::GameAction>& legal,
                                                         std::uint64_t seed, const MoveWeights& weights);

// 15.07 Rapid Ingress in the End of Movement window: the friendly unit in reserves whose best arrival scores highest,
// when that is above 0; nullopt when it isn't offered or nothing scores above 0.
struct RapidIngressPick {
    core::GameAction action;
    double value = 0.0;
    std::string why;
};
[[nodiscard]] std::optional<RapidIngressPick> best_rapid_ingress(analysis::OddsCache& cache, const core::GameState& state,
                                                                 std::uint64_t seed, const MoveWeights& weights);

}  // namespace wh40k::ai::normal
