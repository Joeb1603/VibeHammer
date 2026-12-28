#include "order_choice.hpp"

#include <algorithm>
#include <utility>

#include "army_rules_view.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "stratagem_picks.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

// The running rule's issue_order step while its player chooses an Order (not the other units it is also issued to).
const core::RecordIssueOrder* issuing(const core::GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::ChooseRuleOption>(state.pending->kind)) return nullptr;
    if (!state.army_rules || !state.flow.rule_running || state.flow.rule_running->order_unit) return nullptr;
    const core::RuleResolution& res = *state.flow.rule_running;
    const core::RecordEffect& e = state.army_rules->records.at(res.rule.record).effects.at(res.rule.effect);
    return res.step < e.steps.size() ? std::get_if<core::RecordIssueOrder>(&e.steps[res.step]) : nullptr;
}

// "Cadian Castellan 1 has 2 Orders left this battle round." (its OFFICERs together); an uncounted step's ("can issue one
// Order") says what is left of that instead.
std::string left_words(const core::GameState& state, const core::RecordIssueOrder& step, const std::vector<core::OrderIssue>& issues) {
    const core::RuleResolution& res = *state.flow.rule_running;
    if (step.by_unit || issues.empty()) return "";
    const core::UnitId issuer = issues.front().issuer;
    const std::string name = unit_player_name(state, issuer);
    int left = 0;
    if (step.uncounted) {
        left = step.up_to - res.orders_issued;
    } else {
        const core::Unit* u = core::find_unit_anywhere(state, issuer);
        if (u == nullptr) return "";
        for (const core::Model& m : u->models) {
            if (core::can_issue_orders(state, *u, m)) left += core::orders_left(state, *u, m);
        }
        if (step.up_to > 0) left = std::min(left, step.up_to - res.orders_issued);
    }
    if (left <= 0) return "";
    const bool counted = !step.uncounted && step.up_to == 0;
    return name + " can issue " + std::to_string(left) + (counted ? " more" : "") + (left == 1 ? " Order" : " Orders") +
           (step.uncounted ? " by this rule" : counted ? " this battle round" : " now") + ". ";
}

}  // namespace

std::optional<OrderChoice> order_choice(const core::GameState& state) {
    const core::RecordIssueOrder* step = issuing(state);
    if (step == nullptr) return std::nullopt;
    const core::RuleResolution& res = *state.flow.rule_running;
    const std::vector<core::OrderIssue> issues = core::order_issues(state, res, *step);
    OrderChoice out;
    out.rule = core::record_name(state, res.rule.record);
    out.question = step->by_unit ? "Select an Order" : "Issue an Order";
    out.help = left_words(state, *step, issues) + "An Order lasts until the start of your next Command phase, or until its unit is Battle-shocked" +
               " (unless a rule of the unit says otherwise), " +
               (step->in_addition ? "in addition to the unit's other Orders." : "and replaces the Order the unit has.");
    for (std::size_t i = 0; i < issues.size(); ++i) {
        const core::OrderIssue& x = issues[i];
        auto g = std::find_if(out.groups.begin(), out.groups.end(), [&](const OrderChoiceGroup& o) { return o.order == x.order.name; });
        if (g == out.groups.end()) {
            out.groups.push_back({x.order.name, rule_card(state, x.order.record, x.order.effect).effect, {}});
            g = std::prev(out.groups.end());
        }
        std::string label = unit_player_name(state, x.unit);
        const bool another = std::any_of(issues.begin(), issues.end(), [&](const core::OrderIssue& o) {
            return o.officer != x.officer && o.unit == x.unit && o.order == x.order;
        });
        if (another && x.officer) {
            const core::Model* m = core::find_model(state, *x.officer);
            label += ", by " + (m != nullptr ? m->type_name : std::string("its OFFICER")) + " (model " + std::to_string(x.officer->v) + ")";
        }
        g->answers.push_back({x.unit, std::move(label), core::action::ChooseRuleOption{static_cast<std::uint32_t>(i)}});
    }
    out.done = step->by_unit ? "Select no Order" : "Issue no more Orders";
    out.done_action = core::action::ChooseRuleOption{static_cast<std::uint32_t>(issues.size())};
    return out;
}

}  // namespace wh40k::client
