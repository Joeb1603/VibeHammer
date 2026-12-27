#pragma once

// M149 (D-151): faction stratagems as data (15.01). A stratagem's record (core/state/rule_record.hpp: its "cp", "when"
// and "target", its effects) is attached to the side whose detachment has it (D-147 section 4), and its Stratagem id
// is record_stratagem(its record's index). These read-only queries say where it can be used (its WHEN, at a window or
// at the Shoot decision), on which units (its TARGET, 15.01's one stratagem per unit per phase, 01.07's battle-shocked
// units), what it costs (15.01; 15.01.01's changes: Lord of Chaos, Will of the Hive Mind), and why not. The engine
// (engine/stratagems.cpp) offers and applies it; the client and the bot read the same answers (D-024). With army rules
// off every function returns at its first check.

#include <optional>
#include <string>
#include <vector>

#include "core/state/decision.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/rule_uses.hpp"
#include "core/state/stratagems.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

struct GameState;

// Where a stratagem would be used: an open window's timing and unit, or the Shoot decision (10.02: "your Shooting
// phase", used before a unit is selected to shoot).
struct StratagemMoment {
    std::optional<WindowTiming> timing;
    std::optional<UnitId> unit;
    bool shoot_step = false;
    // M150 (D-152): the move the window's unit ended (AfterMoveEnded), and the Consolidate decision (12.08: "just
    // before a unit Consolidates", used before the unit starts its consolidation move).
    std::optional<MoveType> move;
    bool consolidate_step = false;
    bool pile_in_step = false;  // M181 (D-198, F1): the Pile In decision (12.02: "selected to make a pile-in move")
    // The review of M181: or an Overrun's additional pile-in move (12.06), its unit's OverrunPileIn decision.
    std::optional<UnitId> overrun_pile_in{};
    // M159 (D-165): the set-up (AfterSetUp) and the test (AfterTest) the window is about.
    std::optional<RecordSetUp> how{};
    std::optional<bool> battle_shock{};
    std::optional<bool> passed{};
    // M162 (D-168): a destroys_unit WHEN's victim, a has_shot WHEN's units hit (a TARGET's "hit").
    std::optional<UnitId> victim{};
    std::vector<UnitId> hit{};
    std::optional<Model> last_model{};  // M168 (D-174): a destroyed WHEN unit's last model
    std::vector<UnitId> wounded{};      // M168 (D-174): a has_shot WHEN's units that lost wounds to the attacks
    std::vector<UnitId> lost_models{};  // M175 (D-191, F3): a has_shot WHEN's units that lost models to the attacks
    std::vector<UnitId> targets{};      // M176 (D-192, F1): a has_shot WHEN's units the attacks targeted
    std::vector<UnitId> left{};         // M176 (D-192, F6): a fall back's units it was engaged with as it began
};

// M181b (D-199, W3): the open window's moment (its destroyer, last model, targets, ...), as the engine reads a WHEN there;
// nullopt without an open window. For display (the client's Stratagems panel).
[[nodiscard]] std::optional<StratagemMoment> window_moment(const GameState& state);

// The window timing a stratagem's (or a triggered rule's) trigger opens at.
[[nodiscard]] std::optional<WindowTiming> trigger_timing(RecordTrigger t);

// The record of faction stratagem `s` (nullptr for a core stratagem, or an id the game doesn't carry).
[[nodiscard]] const RuleRecord* faction_stratagem_record(const GameState& state, Stratagem s);
// Side `side`'s faction stratagems (records of kind "stratagem" attached to it), in record order.
[[nodiscard]] std::vector<Stratagem> faction_stratagems(const GameState& state, Side side);
// D-190 part 28: whether `s`'s WHEN can still come this turn for `side`: its phase is this one or a later one of the turn,
// with that phase's player, in this battle round, and 15.01's once per phase (and once per battle) leaves it. Its CP, its
// TARGET and what else the moment needs aren't looked at. For display (the client's stratagem drawer).
[[nodiscard]] bool stratagem_still_to_come(const GameState& state, Side side, Stratagem s);
// Whether side `side` has a faction stratagem whose WHEN is `t` (cheap: no unit is looked at).
[[nodiscard]] bool has_faction_stratagem_on(const GameState& state, Side side, RecordTrigger t);
// A stratagem's name: the core ten's (15), a faction stratagem's as its inventory names it ("ENDLESS IRE").
[[nodiscard]] std::string stratagem_label(const GameState& state, Stratagem s);
// What using `s` (in `mode`) costs before 15.01.01's changes: the core ten's (FAQ Q45's modes), or its record's "cp".
[[nodiscard]] int stratagem_base_cost(const GameState& state, Stratagem s, std::optional<StratagemMode> mode);

// 15.01: why `side` can't use faction stratagem `s` at `moment` on `targets` (its first unit, then "up to" more) with
// `discount` (15.01.01), or nullopt. Its WHEN, its CP, once per phase, each target's TARGET, 15.01's one stratagem per
// unit per phase and 01.07's battle-shocked units.
[[nodiscard]] std::optional<std::string> faction_stratagem_problem(const GameState& state, Side side, Stratagem s,
                                                                   const StratagemMoment& moment,
                                                                   const std::vector<UnitId>& targets,
                                                                   std::optional<RuleBlockRef> discount);
// M168 (D-174, Codex on PR 125): the models of `unit` the stratagem's TARGET can be (its "model" filter; Eye of the
// Gods' CHARACTER model), each selected with the stratagem (UseStratagem::model); empty without one.
[[nodiscard]] bool stratagem_targets_model(const GameState& state, Stratagem s);
[[nodiscard]] std::vector<ModelId> stratagem_target_models(const GameState& state, Stratagem s, const Unit& unit);
// M176 (D-192, F11): a filter that reads where its unit stands or what it can see (an objective, a zone, an edge, a
// unit, an aura, a marker, a terrain area; in any branch): a destroyed unit's WHEN filter of this kind is read with its
// last model as it was.
[[nodiscard]] bool positional_filter(const RecordUnitFilter& f);
// Its WHEN alone (cheap): nullopt when `moment` is one of its moments for `side`.
[[nodiscard]] std::optional<std::string> faction_when_problem(const GameState& state, Side side, Stratagem s,
                                                              const StratagemMoment& moment);
// The target sets `side` can use `s` on at `moment` (each a legal TARGET, CP aside), in unit order: each unit alone,
// then (an "up to N" TARGET) each larger set of units within its rule's aura.
[[nodiscard]] std::vector<std::vector<UnitId>> faction_target_sets(const GameState& state, Side side, Stratagem s,
                                                                   const StratagemMoment& moment);
// Whether `side` can use any faction stratagem at `moment` (with its CP and 15.01.01's changes).
[[nodiscard]] bool can_use_faction_stratagem(const GameState& state, Side side, const StratagemMoment& moment);

// M159 (D-165, own decision): a set-up of a kind listed (a set_up trigger's or WHEN's "how"); a Deep Strike set-up is a
// set-up from strategic reserves too (24.09 sets the unit up from Reserves), so "reserves" holds for it.
[[nodiscard]] bool set_up_listed(const std::vector<RecordSetUp>& listed, RecordSetUp how);

// 15.01.01: the rules that can change the CP cost `base` of a stratagem `side` uses on `targets` (Lord of Chaos: one of
// its units is targeted; Will of the Hive Mind: a friendly TYRANIDS unit within 12" of its model), each a record's
// effect (block 0), unspent this battle round; none for a cost of 0.
// M161 (D-167, S2): `s` the stratagem (a change for some core stratagems only needs it; absent: none of those).
[[nodiscard]] std::vector<RuleBlockRef> stratagem_discounts(const GameState& state, Side side, int base,
                                                            const std::vector<UnitId>& targets,
                                                            std::optional<Stratagem> s = std::nullopt);
// Why `discount` can't change that use's cost, or nullopt.
[[nodiscard]] std::optional<std::string> discount_problem(const GameState& state, Side side, int base,
                                                          const std::vector<UnitId>& targets, const RuleBlockRef& discount,
                                                          std::optional<Stratagem> s = std::nullopt);
// M161 (D-167, S2): the change `discount` lets its use ignore 15.01's once per phase ("regardless").
[[nodiscard]] bool discount_regardless(const GameState& state, std::optional<RuleBlockRef> discount);
// M174 (D-187, TK1): the change `discount` uses its unit's token ("you can use that token": Rapid Ingress set up within
// its range instead of 20.04's area; `discount_problem` checks that set-up).
[[nodiscard]] bool discount_uses_token(const GameState& state, std::optional<RuleBlockRef> discount);
// M161 (D-167, S1): the opponent's rules that increase the cost of `side`'s use on `targets` (each unspent, applied
// whenever it can be: own decision), and the CP they add.
[[nodiscard]] std::vector<RuleBlockRef> stratagem_increases(const GameState& state, Side side,
                                                            const std::vector<UnitId>& targets);
[[nodiscard]] int stratagem_increase(const GameState& state, Side side, const std::vector<UnitId>& targets);
// M161 (D-167, S1): app 02_datasheets: "A Stratagem cannot have its CP increased by more than 1 ... after all modifiers
// have been applied": the cost `cost` of a use whose own cost is `own`, at most `own` + 1.
[[nodiscard]] int capped_stratagem_cost(int own, int cost);
// M167 (D-173): Striding Colossus: the multiplier of a stratagem's stated CP cost when `side` targets `targets` with it
// (the largest of its rules' "multiply" on one of them; 1 without one, or without records in play), and that cost.
// Applied before the opponent's increases and the use's own change; 15.01.01's cap is the multiplied cost + 1.
[[nodiscard]] int stated_cost_multiplier(const GameState& state, Side side, const std::vector<UnitId>& targets);
[[nodiscard]] int stated_cost(const GameState& state, Side side, int stated, const std::vector<UnitId>& targets);
// D-190 part 28: the CP a use by `side` on `targets` takes, as the engine spends it: the stated cost multiplied, the
// opponent's increases, the use's own change and the cap.
[[nodiscard]] int stratagem_use_total(const GameState& state, Side side, Stratagem s, std::optional<StratagemMode> mode,
                                      const std::vector<UnitId>& targets, std::optional<RuleBlockRef> discount);
// The use's CP: `base` changed by `discount` (15.01.01: never below 0).
[[nodiscard]] int discounted_cost(const GameState& state, int base, std::optional<RuleBlockRef> discount);
// The most a 15.01.01 rule of `side` unspent now can take off a cost (0 without one): the CP a use can reach.
[[nodiscard]] int best_discount(const GameState& state, Side side);

// The units the attacks of `attacker` selected as targets (its Shoot action's, or its declared melee attacks'), while
// they wait to be made (the targets_selected moment).
[[nodiscard]] std::vector<UnitId> selected_attack_targets(const GameState& state, UnitId attacker);

}  // namespace wh40k::core
