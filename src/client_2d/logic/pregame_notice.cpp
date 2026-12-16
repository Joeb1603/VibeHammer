#include "pregame_notice.hpp"

#include <algorithm>

#include "core/state/army_rules.hpp"

namespace wh40k::client {

namespace {

std::string kind_suffix(core::RuleKind kind) {
    switch (kind) {
        case core::RuleKind::ArmyRule: return " (army rule)";
        case core::RuleKind::DetachmentRule: return " (detachment rule)";
        case core::RuleKind::Stratagem: return " (stratagem)";
        case core::RuleKind::Enhancement: return " (enhancement)";
        case core::RuleKind::WargearAbility: return " (wargear ability)";
        case core::RuleKind::CoreAbility:
        case core::RuleKind::DatasheetAbility: return {};
    }
    return {};
}

bool army_wide(core::RuleKind kind) {
    return kind == core::RuleKind::ArmyRule || kind == core::RuleKind::DetachmentRule ||
           kind == core::RuleKind::Stratagem;
}

}  // namespace

PregameNotice pregame_notice(const core::GameState& state) {
    PregameNotice n;
    if (!state.army_rules) {
        n.summary = "Army rules are off: only the core rules are played. Each side's army rules, detachment rules, "
                    "enhancements, datasheet and wargear abilities and stratagems are not applied.";
        return n;
    }
    n.army_rules = true;
    // M153 (D-155): the rules are applied by their records since M146 (D-148); the ones that are not are listed.
    n.summary = "Army rules are on. Each side's rules beyond the core rules are applied by their records (D-148); the "
                "ones not applied are listed with why (D-147). In play, the Stratagems panel and the cards beside a "
                "decision word them.";
    for (const core::Side side : {core::Side::A, core::Side::B}) {
        NoticeSide& out = n.sides[core::side_index(side)];
        const core::SideInventory& inv = state.army_rules->sides[core::side_index(side)];
        out.title = std::string(side == core::Side::A ? "Side A" : "Side B") +
                    (state.side(side).name.empty() ? std::string() : ": " + state.side(side).name);
        const int applied = inv.applied();
        out.applied = std::to_string(applied) + (applied == 1 ? " rule applied" : " rules applied") + ", " +
                      std::to_string(inv.not_applied()) + " not applied";
        // M167 (D-173): and the rules not in play (another army faction's), when there are any.
        if (const int idle = inv.not_in_play(); idle > 0) out.applied += ", " + std::to_string(idle) + " not in play";
        for (const core::InventoryRule& r : inv.rules) {
            if (r.status != core::RuleStatus::NotApplied) continue;
            NoticeRule line{r.name + kind_suffix(r.key.kind), r.reason};
            if (army_wide(r.key.kind) || r.units.empty()) {
                out.army.push_back(std::move(line));
                continue;
            }
            for (const std::string& unit : r.units) {
                auto it = std::find_if(out.units.begin(), out.units.end(),
                                       [&unit](const NoticeUnit& u) { return u.name == unit; });
                if (it == out.units.end()) {
                    out.units.push_back(NoticeUnit{unit, {}});
                    it = out.units.end() - 1;
                }
                it->rules.push_back(line);
            }
        }
    }
    return n;
}

}  // namespace wh40k::client
