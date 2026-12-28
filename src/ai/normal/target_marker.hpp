#pragma once

// M211 (D-241): a unit's target marker and the weapon that fires at it ([PLASMA WARHEAD], M210's D-240: the
// Deathstrike). The marker is placed or moved as the unit is selected to shoot, with or without a weapon to shoot; the
// missile, once a battle, is fired in a later turn's Shooting phase if the unit remained stationary and the marker was
// not touched that phase, at every unit within 6" of it, friends included. Read by form (the ability, a place_marker
// step's "replaces"), never by a rule's name.
//
// WarheadValues prices it in unit shares (value.hpp): firing at a spot now, every unit where it stands, less what it
// costs our own units there; and what a spot is worth in our next turn, by who will likely still be there. From these:
// - the marker goes where next turn's missile is worth most (decide_target_marker), and the unit is selected to shoot
//   for that alone when it has no shot worth making (marker_shoot);
// - the missile is held when a better spot next turn is worth more than firing now (held, read by plan_shooting);
// - the unit stays still when its missile is worth firing (move_terms, read by decide_move_units);
// - other units keep out of the 6" (warhead_threats, read by the move score).

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "analysis/odds.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::ai {
struct PolicyResult;  // bot.hpp, which includes move_score.hpp and so this file
}

namespace wh40k::ai::normal {

inline constexpr double kWarheadKept = 0.8;     // a spot's value next turn against the same value now (own decision)
inline constexpr double kStaysThere = 0.8;      // an enemy unit engaged or on an objective is still there next turn ...
inline constexpr double kMovesOff = 0.4;        // ... any other that can move ...
inline constexpr double kComesThere = 0.25;     // ... and one that can reach the objective the spot covers comes to it
inline constexpr double kFriendsThere = 0.25;   // our own unit is still there (it can move out of the way)
inline constexpr double kMarkerMinGain = 0.02;  // unit shares a new spot must gain over the marker's own
inline constexpr double kEnemyFires = 0.5;      // an enemy missile is fired at the marker where we end our turn

// The unit's unspent [PLASMA WARHEAD] weapon (24.26 [ONE SHOT]), if it has one.
struct Warhead {
    core::ModelId model;
    std::size_t weapon = 0;
    std::size_t profile = 0;
};
[[nodiscard]] std::optional<Warhead> unspent_warhead(const core::Unit& unit);

class WarheadValues {
public:
    // `unit`: on the battlefield. Both references must outlive it.
    WarheadValues(analysis::OddsCache& cache, const core::GameState& state, core::UnitId unit);

    [[nodiscard]] bool armed() const { return weapon_.has_value(); }
    // What the missile's attacks at `target` are expected to destroy, in its unit shares.
    [[nodiscard]] double share(const core::Unit& target) const;
    // Fired now at a marker at `at`: the enemy units' shares less our own (`without`: that unit left out).
    [[nodiscard]] double fire(const core::Position& at, std::optional<core::UnitId> without = std::nullopt) const;
    // ... at the unit's own marker, 0 without one.
    [[nodiscard]] double now(std::optional<core::UnitId> without = std::nullopt) const;
    // What a marker at `at` is worth in our next turn (0 in the last battle round).
    [[nodiscard]] double next(const core::Position& at) const;
    [[nodiscard]] double next_now() const;  // the unit's own marker's
    struct Spot {
        core::Position position;
        double value = 0.0;
    };
    // The spots worth the most next turn, the best first (at most `most`), none where nothing is worth anything.
    [[nodiscard]] const std::vector<Spot>& spots() const;
    // What moving the marker to the best spot gains over leaving it (placing it, over none), next turn.
    [[nodiscard]] double gain() const;
    // What keeping the missile for next turn is worth: the best spot, or the marker's own (kWarheadKept).
    [[nodiscard]] double held() const;

private:
    analysis::OddsCache* cache_;
    const core::GameState* state_;
    core::UnitId unit_;
    std::optional<Warhead> weapon_;
    std::optional<core::Position> marker_;
    mutable std::vector<std::pair<core::UnitId, double>> shares_;
    mutable std::optional<std::vector<Spot>> spots_;
};

// The window's use of a target marker's rule, and the marker's place, where the missile is worth most next turn; nullopt:
// another decision, or no spot worth it (the rule is then declined with the window, or placed by the other policies).
[[nodiscard]] std::optional<PolicyResult> decide_target_marker(analysis::OddsCache& cache, const core::GameState& state,
                                                               core::Side side, const std::vector<core::GameAction>& legal);
// At the Shoot step, with no shot worth making: a unit selected to shoot with no weapon for its marker (D-240).
[[nodiscard]] std::optional<PolicyResult> marker_shoot(analysis::OddsCache& cache, const core::GameState& state,
                                                       const std::vector<core::GameAction>& legal);
// A window's use of such a rule (the chooser's playouts end before the missile is fired, so they show it no worth): the
// policy's own answer stands, and the other answers are weighed without it. nullopt: none among `legal`.
[[nodiscard]] bool is_target_marker_answer(const core::GameState& state, const core::GameAction& answer);
[[nodiscard]] std::optional<std::vector<core::GameAction>> without_target_marker_uses(
    const core::GameState& state, const std::vector<core::GameAction>& legal);

// What each kind of move adds for the unit's missile: remaining stationary lets it be fired this turn; an advance or a
// Fall Back stops the unit shooting, so its marker isn't placed or moved.
struct WarheadMoveTerms {
    double stationary = 0.0;
    double cannot_shoot = 0.0;  // 0 or less
};
[[nodiscard]] WarheadMoveTerms warhead_move_terms(analysis::OddsCache& cache, const core::GameState& state,
                                                  core::UnitId unit);
// What a move of `type` adds to its score. `action` above 0: the score's line starts a mission's action worth that, which
// bars the unit's shooting (D-293): the better of the action without the marker and the shooting without the action.
[[nodiscard]] double warhead_move_term(const WarheadMoveTerms& terms, core::MoveType type, double action);

// A marker whose missile may be fired before `unit` moves again, and what `unit` ending its move within 6" of it costs.
struct WarheadThreat {
    core::Position marker;
    double cost = 0.0;
};
[[nodiscard]] std::vector<WarheadThreat> warhead_threats(analysis::OddsCache& cache, const core::GameState& state,
                                                         const core::Unit& unit);

}  // namespace wh40k::ai::normal
