#pragma once

// D-294: a player with hard-coded decisions, for the bot's test scenarios (scenario_suite.hpp). It plays one simple plan
// whatever the bot does, so the same scenario asks the bot the same question every time, and a change of the bot never
// changes its opponent: it uses none of the bot's policy or weights, only the engine's legal actions, the client's auto
// moves (D-050, D-056) and the bot's fixed fallback answers (fallback.hpp, defaults.hpp).
//
// The plans, per unit:
//   Stay    it never moves; it shoots the closest enemy unit it can.
//   Hold    it walks to an objective (the one named, or the closest one its side isn't already crowding, never the
//           opponent's home) and stands on it; it shoots, and never charges.
//   Charge  it runs at the closest enemy unit (or the one named), shoots it and charges it whenever it can reach.
// Every unit fights and piles in when engaged. With `actions` a unit within range of an objective starts the mission's
// actions (16.01) it can. It declines every stratagem and optional rule.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "bot.hpp"
#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "fallback.hpp"

namespace wh40k::ai {

enum class ScriptPlan : std::uint8_t { Stay, Hold, Charge };
[[nodiscard]] std::string_view script_plan_name(ScriptPlan plan);  // "stay", "hold", "charge"
[[nodiscard]] std::optional<ScriptPlan> script_plan_from_name(std::string_view name);

// One unit's own plan, instead of the side's.
struct ScriptOrder {
    core::UnitId unit;
    ScriptPlan plan = ScriptPlan::Stay;
    std::string objective;               // Hold: the objective's name; empty: the player picks
    std::optional<core::UnitId> target;  // Charge: the enemy unit, while it is on the battlefield; none: the closest
};

struct Script {
    ScriptPlan plan = ScriptPlan::Hold;
    std::vector<ScriptOrder> orders;
    bool actions = false;
};

class ScriptedPlayer {
public:
    explicit ScriptedPlayer(Script script) : script_(std::move(script)) {}

    // The action for `side`'s pending decision, a function of the state (and of this turn's moves given up). `stopped`
    // when nothing legal was found.
    [[nodiscard]] BotChoice decide(const core::GameState& state, core::Side side);

private:
    [[nodiscard]] ScriptOrder order_of(core::UnitId unit) const;
    [[nodiscard]] std::optional<core::GameAction> choose(const core::GameState& state, core::Side side,
                                                         const std::vector<core::GameAction>& legal);
    [[nodiscard]] std::optional<core::GameAction> move_units(const core::GameState& state, core::Side side,
                                                             const std::vector<core::GameAction>& legal) const;
    [[nodiscard]] std::optional<core::GameAction> move_models(const core::GameState& state, core::Side side);
    [[nodiscard]] std::optional<core::GameAction> shoot(const core::GameState& state, core::Side side,
                                                        const std::vector<core::GameAction>& legal) const;
    [[nodiscard]] std::optional<core::GameAction> charge(const core::GameState& state,
                                                         const std::vector<core::GameAction>& legal) const;
    [[nodiscard]] std::optional<core::GameAction> charge_move(const core::GameState& state, core::Side side,
                                                              const std::vector<core::GameAction>& legal);

    Script script_;
    std::vector<PlannedStep> plan_;  // the rest of a move, replayed while the state is the one it expects
    LoopGuard guard_;
};

}  // namespace wh40k::ai
