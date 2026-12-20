#pragma once

// M169 (D-176): the bot's answers to the army rules' positional decisions (D-175's new ones), with its `rule_positions`
// key on (MoveWeights): at 0 it answers each as M168b did (the engine's proposal, D-175 section 7).
// - A rule's set-up (decision::SetUpByRule: Screaming Descent's unit from Reserves, Seed Spore Mines' new units, ...):
//   the best of a few candidate set-ups in the rule's area (core's propose_set_up_near towards each enemy unit and each
//   objective, and the engine's own proposal), each scored as best_arrival scores an ingress move (normal/reserves.hpp:
//   the move score of a unit standing there, from the state the engine leaves after the set-up).
// - A rule's marker (decision::PlaceMarker: Surprise Assault's Tunnel Marker): of the spots the engine takes on rings
//   round the rule's unit (and the engine's own), the one farthest from every enemy model (own decision: the marker
//   stands within a few inches of its unit whatever is chosen, and a marker farther from the enemy is the harder to
//   remove and leaves more room to set up by it).
// - A rule's surge move (decision::SurgeMove with a record's offer, D-166 / D-174): made at the surge target by the
//   charge's auto move (normal/flying.hpp's decide_surge_move), as the `surge` key makes 21.01's.
// Legality only from the engine (D-054); deterministic.

#include <cstdint>
#include <optional>
#include <vector>

#include "analysis/odds.hpp"
#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "normal/move_score.hpp"

namespace wh40k::ai::normal {

// The SetUpByRule decision: the best candidate set-up (see the file comment), or nullopt to leave it to the defaults
// (no candidate the engine takes).
[[nodiscard]] std::optional<PolicyResult> decide_rule_set_up(analysis::OddsCache& cache, const core::GameState& state,
                                                             core::Side side, const std::vector<core::GameAction>& legal,
                                                             std::uint64_t seed, const MoveWeights& weights);

// The PlaceMarker decision: the legal spot farthest from every enemy model (see the file comment), or nullopt.
[[nodiscard]] std::optional<PolicyResult> decide_place_marker(const core::GameState& state, core::Side side,
                                                              const std::vector<core::GameAction>& legal);

// Whether the surge move offered now (decision::SurgeMove) is a record's (an army rule's, D-166 / D-174).
[[nodiscard]] bool rule_surge_offered(const core::GameState& state);

}  // namespace wh40k::ai::normal
