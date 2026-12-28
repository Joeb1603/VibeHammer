#pragma once

// M202 (D-232): Astra Militarum's Orders (Voice of Command) as data, read-only queries: an Order's definition (OR1), the
// Orders affecting a unit, the Orders an issue_order step can issue now (OR2, OR3) and the other units an issued Order
// may also be issued to (OR3). The engine's side is engine/orders.cpp.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/state/army_rules.hpp"
#include "core/state/game_state.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/triggered_rules.hpp"
#include "core/types/ids.hpp"

namespace wh40k::core {

// OR1: an Order a side's records define ({"order": name, "do": [...]}): its definition's record and effect.
struct OrderRef {
    std::uint32_t record = 0;
    std::uint32_t effect = 0;
    std::string name;
    friend bool operator==(const OrderRef&, const OrderRef&) = default;
};

// Whether a record in play reads Orders (RuleRecord::orders).
[[nodiscard]] bool orders_in_play(const ArmyRulesState& rules);
// The Orders `side`'s records define, in record order (the first definition of a name, compared without case).
[[nodiscard]] std::vector<OrderRef> side_orders(const ArmyRulesState& rules, Side side);
[[nodiscard]] std::optional<OrderRef> find_order(const ArmyRulesState& rules, Side side, std::string_view name);
// Two Orders' names are the same Order (compared without case: "MOVE! MOVE! MOVE!" and "Move! Move! Move!").
[[nodiscard]] bool same_order(std::string_view a, std::string_view b);
// An entry of GameState::rule_effects that is an Order affecting its unit (its effect an Order's definition).
[[nodiscard]] bool is_order_entry(const ArmyRulesState& rules, const ActiveRuleEffect& x);
// OR4: an entry of `unit`'s holds a "share_orders" block (COORDINATED ACTION): it shares its Orders.
[[nodiscard]] bool shares_orders(const GameState& state, UnitId unit);
// OR4: units `a` and `b` share their Orders: each has an entry of the same "share_orders" effect (one stratagem's
// units share with each other, never with another use's).
[[nodiscard]] bool orders_shared(const GameState& state, UnitId a, UnitId b);
// The Orders affecting `unit` now, in the order they were issued: its own, then (OR4) those of a unit it shares its
// Orders with; each name once.
[[nodiscard]] std::vector<std::string> unit_orders(const GameState& state, const Unit& unit);
// OR1's filter part: `unit` is affected by the Order `name` (nullptr: by any Order).
[[nodiscard]] bool affected_by_order(const GameState& state, const Unit& unit, const std::string* name);

// OR2: one Order an issue_order step can issue now: the OFFICER model that issues it (none: the unit's own, "by":
// "unit") and its unit, the Order, and the unit it is issued to.
struct OrderIssue {
    std::optional<ModelId> officer;
    UnitId issuer{};
    OrderRef order;
    UnitId unit{};
    friend bool operator==(const OrderIssue&, const OrderIssue&) = default;
};
// The Orders the running resolution's issue_order step can issue now, in order: each OFFICER model of the rule's unit (in
// model order) with Orders left (OR2: its allowances, OR3: "order_count"), each Order it can issue (side_orders' order),
// each eligible unit of its side on the battlefield (unit order) within range of it (6", OR3: "order_range"), not
// battle-shocked. Empty while the step waits for an Order's other units (RuleResolution::order_unit), once its "up_to"
// is reached, or when it is not running.
[[nodiscard]] std::vector<OrderIssue> order_issues(const GameState& state, const RuleResolution& res,
                                                   const RecordIssueOrder& step);

// OR3: the other units the Order just issued (RuleResolution::order_unit) may also be issued to: an "order_also" block
// of its OFFICER's (the first that applies and has a candidate), its candidates in unit order, how many of them ("up
// to"; "any": all of them), and whether every one is (no choice).
struct OrderAlso {
    RuleBlockRef block;
    std::vector<UnitId> candidates;
    int up_to = 0;
    bool every = false;
};
[[nodiscard]] std::optional<OrderAlso> order_also(const GameState& state, const RuleResolution& res);

// OR2/OR3: how an Order about to be issued is counted: the allowance it counts against (the first that allows it with
// Orders left; none: uncounted, or a unit's own Order), and the once-per "order_count" it spends where the allowance's
// count needed it (Servo-scribes).
// `command_only`: issued in its player's Command phase beyond what holds in every phase (IssuedOrder::command_only).
struct OrderCount {
    std::optional<RuleBlockRef> allowance;
    std::vector<RuleBlockRef> spent;
    bool command_only = false;
};
[[nodiscard]] OrderCount order_count(const GameState& state, const OrderIssue& issue, bool uncounted);
// M209 (D-239, F4): the TRANSPORT whose "one_officer" range lets the embarked officer issue it (IssuedOrder::through); none
// for an OFFICER on the battlefield or one that another rule lets issue Orders from there.
[[nodiscard]] std::optional<UnitId> order_through(const GameState& state, const OrderIssue& issue);
// OR3: the officer's "next" blocks that hold now ("The next Order issued by this model": spent once it has issued one),
// each with the unit that spends it (its own, or the TRANSPORT whose "embarked" range it is).
struct NextOrderBlock {
    UnitId owner{};
    RuleBlockRef block{};
};
[[nodiscard]] std::vector<NextOrderBlock> next_order_blocks(const GameState& state, UnitId unit, ModelId officer);

// OR2: the Orders `officer` (a model of `unit`) can still issue this battle round, counted ones (its allowances' counts
// and "order_count"s less those it has issued); 0 for a model that can issue none.
[[nodiscard]] int orders_left(const GameState& state, const Unit& unit, const Model& officer);
// OR2/OR3: `officer` (a model of `unit`) can issue Orders now, counted or not: it has an allowance, and (embarked within
// a TRANSPORT) an "embarked" range lets it issue them from there.
[[nodiscard]] bool can_issue_orders(const GameState& state, const Unit& unit, const Model& officer);

}  // namespace wh40k::core
