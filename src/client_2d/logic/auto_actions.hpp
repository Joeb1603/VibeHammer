#pragma once

// Decisions the client answers by itself (client only: every action still goes through
// GameSession::submit, so it is validated and recorded like any other step):
// - "Skip steps with nothing to do" (D-036, M23): the only legal action is to end a step or pass, or
//   (D-047, M31) every pile-in or consolidation left is too small to matter (fight_move_skip).
// - "Allocate damage automatically" (D-038, M25): the defender's allocation order (05.03) and casualty
//   order (05.04) take their defaults, unless a bot plays the defender (D-054: the bot answers its own). The
//   default casualty order is D-058's (M47): furthest from the action first, keeping coherency.
// - "Auto-place the rest of my army" (D-082 part 2, M76): while a side that asked for it sets up a unit (D-081), its
//   lowest-id unit with a legal spot goes where core proposes (Auto-place's spot). It never declares a unit not set up
//   (CannotSetUp): once only units without a spot are left it stops, and the player decides.

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/engine/actions.hpp"
#include "core/state/game_state.hpp"
#include "session.hpp"
#include "undo_groups.hpp"

namespace wh40k::client {

// D-282 (the playtest of 2026-12-26): "Not again this phase" on a reaction window that follows no roll: the player's
// windows of the same moment (the same side, battle round, turn, phase and timing) that offer nothing beyond what that
// window offered (the same stratagems and rules, whatever their units) are declined for the rest of the phase.
struct QuietWindows {
    core::Side side = core::Side::A;
    int round = 0;
    std::optional<core::Side> turn;
    core::Phase phase = core::Phase::None;
    core::WindowTiming timing = core::WindowTiming::BeforeRoll;
    std::vector<std::string> offers;  // window_offer_keys of the window it came from
};

// The stratagems and rules `legal` offers in a window, each once ("s3", "r12/0"), sorted; "?" for any other answer.
[[nodiscard]] std::vector<std::string> window_offer_keys(const std::vector<core::GameAction>& legal);

// The quiet windows of the reaction window now pending (one that follows no roll, at a moment that can come again in
// the phase: after an enemy move, an enemy's fight, ...), or nullopt.
[[nodiscard]] std::optional<QuietWindows> quiet_windows_for(const core::GameState& state,
                                                            const std::vector<core::GameAction>& legal);

// DeclineStratagems when the window now pending is one `quiet` covers; nullopt otherwise.
[[nodiscard]] std::optional<core::GameAction> quiet_window_decline(const core::GameState& state,
                                                                   const std::vector<core::GameAction>& legal,
                                                                   const QuietWindows& quiet);

struct AutoSettings {
    bool skip_empty_steps = true;  // D-036, D-047
    bool auto_allocate = false;    // D-038; off by default since D-051 (casualties picked on the board)
    // D-054 (M39): the sides a bot plays, indexed by side_index. auto_allocate never answers their decisions;
    // the forced skips (a lone skip, D-047) still apply to them, as to a human.
    std::array<bool, 2> bot_controlled{};
    // D-082 part 2 (M76): the sides that asked to auto-place the rest of their army, indexed by side_index (client
    // state; never a bot's side: a bot sets its own units up, D-081).
    std::array<bool, 2> auto_deploy{};
    // D-282: the windows the players asked not to be offered again this phase (never a bot's side): each "Not again
    // this phase" adds one, so a second click (another moment, or the other player's) keeps the first.
    std::vector<QuietWindows> quiet;
};

// End shooting / charging / pile-ins / consolidations, pass in the fight sequence, skip an overrun pile-in.
[[nodiscard]] bool is_skip(const core::GameAction& action);

// The action, if `legal` is exactly one action and it is a skip (nothing else can be done).
[[nodiscard]] std::optional<core::GameAction> lone_skip(const std::vector<core::GameAction>& legal);

// D-185 (the playability review's item 4): DeclineStratagems for a window at the start of a Fight phase in which no
// unit of either side is eligible to fight (12.01): its stratagems, and the rules' uses that only modify attacks (Chance
// for Glory), can change nothing. A window offering a rule's use that does more (Demagogue ends a battle-shock) is the
// player's. nullopt otherwise.
[[nodiscard]] std::optional<core::GameAction> pointless_window_decline(const core::GameState& state,
                                                                       const std::vector<core::GameAction>& legal);

// D-185 (Joe's playtest of 2026-12-22): PassFight at a Fight step selection when every unit offered has nothing to
// attack (idle_fighter_reason: not engaged, no enemy within 5") and the Appendix's pass is legal ("Eligible to Fight,
// but Unable to Fight"): passing keeps them eligible should an enemy come close. Not with a record in play that acts
// when a unit is selected to fight. nullopt otherwise.
[[nodiscard]] std::optional<core::GameAction> idle_fight_pass(const core::GameState& state,
                                                             const std::vector<core::GameAction>& legal);

// The action the client takes by itself for this decision under `settings`, if any: a lone skip, the
// first (default) allocation order, or the default casualty order (CasualtyPlan's, D-058). Under
// skip_empty_steps, also the step's skip when every pile-in or consolidation left is pointless (D-047). M76: under
// auto_deploy, a set-up at core's proposal (the first DeployUnit button: the lowest-id unit with a legal spot).
[[nodiscard]] std::optional<core::GameAction> next_auto_action(const core::GameState& state,
                                                               const std::vector<core::GameAction>& legal,
                                                               AutoSettings settings);

// Submits next_auto_action, one after another, while there is one. `submit` applies one (true if
// accepted); the default is session.submit. Returns the actions applied. `limit` only guards against a bug.
std::vector<core::GameAction> run_auto_actions(GameSession& session, AutoSettings settings,
                                               const std::function<bool(const core::GameAction&)>& submit = {},
                                               std::size_t limit = 256);

// D-082 part 2 (M76): whether an automatic action is a unit set up (D-081), which is an Undo group of its own (D-039:
// Undo takes back the last set-up).
[[nodiscard]] bool is_set_up(const core::GameAction& action);

// run_auto_actions inside the Undo group open in `groups`: each automatic set-up (is_set_up) closes the group open so
// far and opens one of its own (the player's, InputOwner::Human: they asked for it), so every unit set up is one group;
// the other automatic actions stay in the group open when they are taken. The caller ends the last group as before.
std::vector<core::GameAction> run_auto_actions_grouped(GameSession& session, AutoSettings settings, UndoGroups& groups,
                                                       const std::function<bool(const core::GameAction&)>& submit = {},
                                                       std::size_t limit = 256);

// D-038: the units that still have a valid shot (the engine offers a Shoot template only for a unit with
// at least one, D-016), in legal-action order, each once.
[[nodiscard]] std::vector<core::UnitId> units_that_can_still_shoot(const std::vector<core::GameAction>& legal);

}  // namespace wh40k::client
