#pragma once

// D-293 (mission_actions, the playtest of 2026-12-26): the bot performs the mission cards' actions (16.01, D-122:
// Cleanse, Plunder, a primary's own). An action is worth the VP the cards score once it is completed, over the rest of
// the battle as things stand (core::forecast_vp turn by turn, a later turn counting less), and costs what the unit
// would have done instead: its shooting and its charge (16.01: it can do neither this turn). Read from the action's data
// and the cards' forecast, never by an action's name. The decisions are in normal/action_picks.hpp.

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "analysis/terrain_sight.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::ai::normal {

struct MoveWeights;

// The bot performs actions in this game: the key is above 0, it reads the cards (cards_on) and there are actions.
[[nodiscard]] bool mission_actions_on(const core::GameState& state, const MoveWeights& weights);

// `side`'s cards' VP less the opponent's over the rest of the battle were nothing to move: each turn's scorings
// (scorings_after_turn) forecast in that turn, so a "this turn" tag or record counts in the current one only, each turn
// after the current one x kLaterTurn of the one before.
inline constexpr double kLaterTurn = 0.85;
[[nodiscard]] double rest_of_battle_vp(const core::GameState& state, core::Side side);

// What completing actions is worth to `side` in `state`, the actions its units already perform counted as completed.
class ActionValues {
public:
    ActionValues(const core::GameState& state, core::Side side);
    // The VP completing the action adds. An action any number of units can start (Cleanse: 2 VP for one objective, 5 for
    // two) is worth its share of the best set with the other units' starts in `others`, when that is more. 0 when its
    // COMPLETES' condition isn't met as things stand. `cost`: the VP another unit gives up by starting its own; it joins
    // the set only when it adds more than that (nullptr: 0).
    using Cost = std::function<double(core::UnitId)>;
    [[nodiscard]] double vp(const core::action::StartAction& start, std::span<const core::action::StartAction> others = {},
                            const Cost& cost = nullptr);
    // Counts the action as completed from now on.
    void take(const core::action::StartAction& start);
    [[nodiscard]] core::GameState& state() noexcept { return base_; }
    void refresh() {  // after state() changed
        base_vp_ = rest_of_battle_vp(base_, side_);
        known_.clear();
    }

private:
    [[nodiscard]] double completed_vp(const core::GameState& from, double from_vp,
                                      const core::action::StartAction& start) const;
    [[nodiscard]] bool completes(const core::action::StartAction& start);  // its COMPLETES' condition is met as things stand
    [[nodiscard]] double set_vp(std::span<const core::action::StartAction> set);  // completing all of them (one action)
    core::GameState base_;
    core::Side side_ = core::Side::A;
    double base_vp_ = 0.0;
    std::map<std::pair<std::size_t, std::vector<std::pair<int, std::uint32_t>>>, double> known_;  // set_vp's, by subjects
};

// For the move score, in our Movement phase: the VP of the best action `unit` could start this turn from where it ends
// a normal move. The units that have already moved take theirs first. Built once per move decision.
class ActionPositions {
public:
    // `sight`: the decision's, on terrain (nullptr: the engine answers what an end sees).
    // `cost`: the VP one of our units that has moved gives up by starting an action (its shooting): it takes one only for
    // more than that (nullptr: 0).
    using Cost = std::function<double(const core::GameState&, const core::Unit&)>;
    ActionPositions(const core::GameState& origin, const core::Unit& us,
                    std::shared_ptr<analysis::TerrainSight> sight = nullptr, const Cost& cost = nullptr);
    [[nodiscard]] double vp(std::span<const core::Position> ends);

private:
    [[nodiscard]] bool may_see(std::span<const core::Position> ends, const core::Unit& us, const core::Unit& enemy);
    ActionValues values_;
    core::UnitId unit_;
    std::shared_ptr<analysis::TerrainSight> sight_;
    std::vector<core::Position> last_ends_;
    double last_vp_ = 0.0;
    std::vector<std::size_t> from_;  // the objectives it is within range of now
    std::vector<std::size_t> actions_;  // the ones a unit of ours could start this turn
    // By action and subject, and by what the cards read of the end: who controls each objective, and what each side would
    // score as this turn ends.
    using End = std::pair<std::vector<int>, std::pair<int, int>>;
    std::map<std::tuple<std::size_t, int, std::uint32_t, End>, double> known_;
};

}  // namespace wh40k::ai::normal
