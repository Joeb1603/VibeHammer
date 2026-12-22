#pragma once

// The engine API: the only way in or out of the rules (CLAUDE.md, Engine API).
// GameState is a plain value; these are free functions. Every action answers state.pending.

#include <optional>
#include <string>
#include <vector>

#include "core/dice/dice.hpp"
#include "core/engine/actions.hpp"
#include "core/engine/events.hpp"
#include "core/engine/validation.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

// Starts the first battle round (D-003) and advances to the first decision. D-081 (M74): when units wait to be set up
// (GameState::undeployed, a deployment by hand), the deployment step comes first (Stage::Deploy) and battle round 1
// starts after the last unit is handled. D-095 (M94): every dice roll on the way is made at once (see apply_action);
// start_game_paced stops at the first roll instead.
// Precondition: state.flow.stage == Stage::NotStarted (std::logic_error otherwise).
std::vector<GameEvent> start_game(GameState& state);
std::vector<GameEvent> start_game(GameState& state, DiceSource& dice);

// Every action `side` may take now. Empty unless `side` owns the pending decision. Discrete
// decisions list every legal action; continuous/ordering decisions return templates (D-004, D-013;
// see is_template).
[[nodiscard]] std::vector<GameAction> legal_actions(const GameState& state, Side side);

// Whether `side` may take `action` now; reasons cite rules.
[[nodiscard]] ValidationResult validate_action(const GameState& state, Side side, const GameAction& action);

// Applies a validated action (std::logic_error if it is not valid), then advances the game to the
// next decision. Returns everything that happened. The first overload rolls dice with
// SeededDice(state.dice); the second lets tests script them.
// D-095 (M94): the engine stops at every roll point with a RollDice decision; apply_action answers each one at once,
// for its roller (the decision's side), from the same dice and inside the same rollback, so the next decision is never
// a RollDice and every roll is made where the action made it before M94 (the roll closure). apply_action_paced stops at
// each RollDice instead.
std::vector<GameEvent> apply_action(GameState& state, Side side, const GameAction& action);
std::vector<GameEvent> apply_action(GameState& state, Side side, const GameAction& action, DiceSource& dice);
// M54: the same as the DiceSource overload, with the copy kept for the rollback (D-026) made in `backup` by
// copy assignment, so a caller applying many actions (the bot's simulator) reuses its allocations instead
// of copying the whole state each time. `backup` is scratch: afterwards it holds no particular state.
std::vector<GameEvent> apply_action(GameState& state, Side side, const GameAction& action, DiceSource& dice,
                                    GameState& backup);

// ---- D-095 (M94): engine-paced dice rolls ----
// The same as start_game / apply_action, but stopping at the next decision even when it is a RollDice, so a player can
// make each roll (the client's Roll button, GameSession; format-2 replays record those answers). Answering every
// RollDice that follows, each from the same dice, gives exactly what start_game / apply_action give.
std::vector<GameEvent> start_game_paced(GameState& state);
std::vector<GameEvent> start_game_paced(GameState& state, DiceSource& dice);
std::vector<GameEvent> apply_action_paced(GameState& state, Side side, const GameAction& action);
std::vector<GameEvent> apply_action_paced(GameState& state, Side side, const GameAction& action, DiceSource& dice);
std::vector<GameEvent> apply_action_paced(GameState& state, Side side, const GameAction& action, DiceSource& dice,
                                          GameState& backup);

// Whether the pending decision is a RollDice.
[[nodiscard]] bool roll_pending(const GameState& state);

// What the pending RollDice rolls, for showing it before it is made (the client's pre-roll card, D-024: the client
// works none of it out itself). nullopt unless a RollDice is pending.
struct RollDiceInfo {
    RollKind roll = RollKind::Hit;
    UnitId unit;                   // the unit the roll is for (decision::RollDice::unit)
    Side roller = Side::A;         // its controlling player, who makes the roll
    std::optional<UnitId> target;  // an attack's target: random A, hit, wound, save and damage rolls
    // How many dice are rolled. D-096: a damage roll is one attack's D (D-069).
    int dice = 0;
    // D-096: a damage roll's model (05.04 Select Model: the one the casualty order selects for the attack).
    std::optional<ModelId> model;
    std::string expression;  // each roll: "D6", "2D6", or a random characteristic such as "D3+1" (random A, damage)
    // The result each die (or the 2D6 of a battle-shock roll) needs, where one number says it: a hit roll's BS/WS
    // (05.01; none for [TORRENT]), a wound roll's required result (05.02), the unit's Leadership (01.06).
    std::optional<int> need;
    // M147 (D-149): a RollDice{Reroll}: the roll whose dice are re-rolled, those dice (indices into the window's dice)
    // and the rules that re-roll them (by name). Empty otherwise.
    std::optional<RollKind> rerolling{};
    std::vector<std::size_t> reroll_dice{};
    std::vector<std::string> reroll_rules{};
    // M148 (D-150): a triggered rule's roll (RuleTest, RuleMortalWounds, RuleRoll): the rule's name, and a test's kind.
    std::string rule{};
    bool battle_shock_test = false;
    friend bool operator==(const RollDiceInfo&, const RollDiceInfo&) = default;
};
[[nodiscard]] std::optional<RollDiceInfo> roll_dice_info(const GameState& state);

// M104 (D-106): 24.02 for 24.08: the Deadly Demise instances a SelectDeadlyDemise answer picks from (its `instance`
// indexes them); empty when no deadly demise is being resolved.
[[nodiscard]] std::vector<DiceExpr> deadly_demise_choices(const GameState& state);

// D-096 (M95): whether the pending decision is a reaction window (UseStratagems).
[[nodiscard]] bool window_pending(const GameState& state);

// D-096: a stratagem the deciding side can use in the open window.
struct StratagemOption {
    Stratagem stratagem = Stratagem::CommandReroll;
    std::string name;  // "Command Re-roll"
    std::string rule;  // "15.02"
    int cost = 0;      // CP (15.01); D-097: its use cost in `mode` (Into the Fray 2CP)
    // D-097 (M96): for the windows that follow no roll, the mode (Heroic Intervention) and the friendly units it can
    // target, in unit order; empty for a roll's window (its target is the window's unit).
    std::optional<StratagemMode> mode{};
    std::vector<UnitId> targets{};
    // M112 (D-114): 15.03 Epic Challenge's CHARACTER models of its target (the window's unit), one of which its answer
    // selects (action::UseStratagem::model), in model order; empty for every other stratagem.
    std::vector<ModelId> models{};
    friend bool operator==(const StratagemOption&, const StratagemOption&) = default;
};

// M147 (D-149): a record's optional re-roll or roll change the deciding side can use on the window's roll (01.03.02:
// the roller's; its answer is action::UseRule with `ref` and the dice).
struct RuleOption {
    RuleBlockRef ref;
    std::string name;            // the rule's name ("Mark of Legend")
    RecordDice dice = RecordDice::One;  // a re-roll's dice: "any" picks any of `pickable`, "one" one roll
    std::optional<int> set_to;   // a die set to this value instead (01.05.08)
    RuleLimit limit = RuleLimit::None;
    std::vector<bool> pickable;  // per die: the rule can re-roll (or set) it now
    bool whole_roll = false;     // a roll of several dice added together: re-rolled in full (01.05.02)
    std::vector<std::size_t> failed;  // "any" on hit or wound rolls: the failed ones, its first answer
    // M148 (D-150): a triggered rule (a window that follows no roll): its UseRule names `unit` (its subject; none: the
    // army's rule) and no dice.
    std::optional<UnitId> unit{};
    bool triggered = false;
    friend bool operator==(const RuleOption&, const RuleOption&) = default;
};

// D-096: what the open window offers, for the client and the bot (D-024: they work none of it out themselves). nullopt
// unless a window is pending.
struct WindowInfo {
    WindowTiming timing = WindowTiming::AfterRoll;
    // The roll the window comes after (or before), and the unit it is for. D-097: an EndOfPhase window has neither; an
    // AfterAttacks window's unit is the enemy unit that has just fought.
    std::optional<RollKind> roll = RollKind::Hit;
    std::optional<UnitId> unit;
    Side side = Side::A;            // the deciding side
    int command_points = 0;         // its CP
    std::vector<StratagemOption> options;  // what it can use here (none: it can only decline)
    std::vector<int> faces;                // the roll's dice (AfterRoll)
    std::vector<bool> pickable;            // per die: Command Re-roll can pick it (01.05.02: not re-rolled before)
    bool whole_roll = false;               // a charge roll: Command Re-roll re-rolls it in full, no die is picked
    // BeforeRoll: the roll the window comes before, as roll_dice_info gives it once it waits (Insane Bravery's
    // battle-shock roll, for its pre-roll card).
    std::optional<RollDiceInfo> next_roll;
    // AfterRoll: the roll as its event, judged from its dice now (as DiceRerolled::result would give it), so the client
    // can show the roll's card without working anything out.
    std::optional<event::RerolledRoll> result;
    // M147 (D-149): AfterRoll: the records' optional re-rolls and roll changes the deciding side can use (the roller's).
    std::vector<RuleOption> rule_options{};
    friend bool operator==(const WindowInfo&, const WindowInfo&) = default;
};
[[nodiscard]] std::optional<WindowInfo> window_info(const GameState& state);

// D-100 (M98): the refusal `side` would get using `stratagem` on `target` (in `mode`) in a window of `timing` for
// `window_unit` (the unit the window is for: D-097, D-099), were that window opened in `state` as it stands; nullopt if
// it could use it there. The window's own checks (15.01, 01.07, the stratagem's WHEN and TARGET), for the windows that
// follow no roll (a roll's stratagem, or a roll window, gives the stratagem's WHEN). Read-only, for the bots' forecasts
// (D-024): would Crushing Impact be offered at the end of a charge move still being planned?
[[nodiscard]] std::optional<std::string> forecast_stratagem_problem(const GameState& state, Side side,
                                                                    Stratagem stratagem, WindowTiming timing,
                                                                    std::optional<UnitId> window_unit, UnitId target,
                                                                    std::optional<StratagemMode> mode = std::nullopt);

// 01.03: the active player. Between turns (and during the deployment step, D-081), the player who takes the first
// turn; while a unit is selected to move, shoot or fight, that unit's controlling player; otherwise the player whose
// turn it is. Not the same as state.pending->side (e.g. 05.03/05.04 belong to the opposing player).
[[nodiscard]] Side active_side(const GameState& state);

// The player whose turn it is (07.02). Meaningful once the game has started.
[[nodiscard]] Side turn_side(const GameState& state);

// What the engine would wait for in this state, from the state alone; after an apply_action this equals state.pending
// (an invariant the tests check) but for three decisions, whose answer it doesn't work out: a triggered rule's step
// (FlowState::rule_running, D-150), a roll-off (FlowState::roll_off, D-128) and a redeploy (Stage::Redeploy, D-152).
// The game always reads state.pending; only tests that build a state by hand call this.
[[nodiscard]] std::optional<PendingDecision> compute_decision(const GameState& state);

}  // namespace wh40k::core
