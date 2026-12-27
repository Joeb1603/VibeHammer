#include "stratagem_drawer.hpp"

#include <algorithm>
#include <utility>
#include <variant>

#include "action_text.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/record_stratagems.hpp"
#include "dice_cards.hpp"
#include "reaction_card.hpp"
#include "stratagem_picks.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

// A window on a roll is answered on the dice card, where the die to re-roll is picked.
bool about_a_roll(const core::GameState& state) {
    const std::optional<core::WindowInfo> w = core::window_info(state);
    return w && (w->timing == core::WindowTiming::AfterRoll || w->timing == core::WindowTiming::BeforeRoll);
}

std::vector<DrawerUse> uses_of(const core::GameState& state, core::Side side, const std::vector<core::GameAction>& legal,
                               core::Stratagem s) {
    std::vector<DrawerUse> out;
    for (const core::GameAction& a : legal) {
        const auto* use = std::get_if<core::action::UseStratagem>(&a);
        if (use == nullptr || use->stratagem != s || shoot_step_stratagem_does_nothing(state, a)) continue;
        // Another mode or model, or a second use the short words don't tell apart: in full.
        std::string label = action_label(state, a);
        const std::string full = label;
        if (!use->mode && !use->model) {
            std::string brief = "Use on " + unit_display_name(state, use->unit);
            for (const core::UnitId other : use->also) brief += " and " + unit_display_name(state, other);
            // The card's chip is the stated cost: another one (Striding Colossus, Malign Presence, Lord of Chaos) is said here.
            std::vector<core::UnitId> targets{use->unit};
            targets.insert(targets.end(), use->also.begin(), use->also.end());
            const int cost = core::stratagem_use_total(state, side, s, use->mode, targets, use->discount);
            if (use->discount || cost != core::stratagem_base_cost(state, s, use->mode)) brief += ", " + std::to_string(cost) + " CP";
            if (std::none_of(out.begin(), out.end(), [&](const DrawerUse& u) { return u.label == brief; })) label = std::move(brief);
        }
        const bool cut = label != full && (use->discount || !use->also.empty());  // by which rule, with whom
        out.push_back(DrawerUse{use->unit, std::move(label), a, cut ? full : std::string()});
    }
    return out;
}

}  // namespace

std::string without_cost(std::string summary) {
    const std::size_t open = summary.rfind(" (");
    if (open == std::string::npos || !summary.ends_with("CP).")) return summary;
    const std::string price = summary.substr(open + 2, summary.size() - open - 2 - 4);
    if (price.empty() || !std::all_of(price.begin(), price.end(), [](char c) { return c >= '0' && c <= '9'; })) return summary;
    return summary.substr(0, open) + ".";
}

StratagemDrawer stratagem_drawer(const core::GameState& state, core::Side side) {
    StratagemDrawer out;
    out.side = side;
    out.command_points = state.command_points[core::side_index(side)];
    if (state.army_rules) {
        for (const core::InventoryRule& r : state.army_rules->sides[core::side_index(side)].rules) {
            if (r.key.kind != core::RuleKind::DetachmentRule) continue;
            out.rules += (out.rules.empty() ? "" : ", ") + title_case(r.name);
        }
    }
    const bool on_roll = about_a_roll(state);
    const std::vector<core::GameAction> legal =
        state.pending && state.pending->side == side ? core::legal_actions(state, side) : std::vector<core::GameAction>{};
    const core::StratagemRecord& used = state.stratagems[core::side_index(side)];
    const auto listed = [](const std::vector<core::Stratagem>& v, core::Stratagem s) {
        return std::find(v.begin(), v.end(), s) != v.end();
    };
    for (StratagemRow& row : stratagem_list(state, side)) {
        DrawerCard card;
        card.name = title_case(row.card.name);
        card.price = std::to_string(row.card.cp) + " CP";
        const std::string when = plain_text(row.card.when);
        const bool to_come = core::stratagem_still_to_come(state, side, row.stratagem);
        const bool poor = out.command_points <
                          core::stratagem_base_cost(state, row.stratagem, std::nullopt) - core::best_discount(state, side);
        if (row.usable && !on_roll) card.uses = uses_of(state, side, legal, row.stratagem);
        const bool now = row.usable && (on_roll || !card.uses.empty());
        const bool faction = row.faction;
        const bool reroll = row.stratagem == core::Stratagem::CommandReroll;
        if (now) {
            card.note = on_roll ? "Answer it on the dice card." : when;
        } else if (listed(used.used_this_battle, row.stratagem)) {  // 15.01: once per battle, once per phase
            card.note = "Already used this battle. " + when;
        } else if (listed(used.used_this_phase, row.stratagem)) {
            card.note = "Already used this phase. " + when;
        } else if (poor) {
            card.note = "You have " + std::to_string(out.command_points) + " CP. " + when;
        } else if (row.refused) {  // it could be used at this moment, but for this
            card.note = plain_text(row.why) + (row.why.ends_with('.') ? " " : ". ") + when;
        } else if (row.usable) {
            card.note = "No unit would gain from it now. " + when;
        } else {
            card.note = when;
        }
        card.row = std::move(row);
        std::vector<DrawerCard>& group = now                 ? out.now
                                         : !faction && !reroll ? out.core_rest
                                         : to_come && !poor    ? out.later
                                                               : out.not_now;
        group.push_back(std::move(card));
    }
    return out;
}

}  // namespace wh40k::client
