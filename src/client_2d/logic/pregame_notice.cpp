#include "pregame_notice.hpp"

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

#include "core/state/army_rules.hpp"
#include "dice_cards.hpp"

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

std::string rule_reason_words(const std::string& reason) {
    // The inventory's fixed reasons (core/data/rules_inventory.cpp), each in words.
    static const std::array<std::pair<std::string_view, std::string_view>, 7> kWords{{
        {"D-147: no record yet", "not in the game yet"},
        {"D-146/D-147: stale record (its source text changed)", "not in the game: its text has changed since it was written"},
        {"D-178: out: Crucible content (D-163 section 4)", "left out: Crucible content"},
        {"D-148: by its record", "in the game"},
        {"D-153: by its record and a hand-written rule", "in the game"},
        {"D-147: not in the army's rules", "not in this army's rules"},
        {"24.02 (D-105): an unreadable core ability", "a core ability the game can't read"},
    }};
    for (const auto& [code, words] : kWords) {
        if (reason == code) return std::string(words);
    }
    return plain_text_codes(reason);
}

PregameNotice pregame_notice(const core::GameState& state) {
    PregameNotice n;
    if (!state.army_rules) {
        // M182a (D-201, M183's check): the core abilities on datasheets (Feel No Pain, Deep Strike, ...) and the core
        // stratagems are core rules, so they are still played.
        n.summary = "Army rules are off: only the core rules are played, with the core abilities on the datasheets "
                    "(Feel No Pain, Deep Strike, Scouts, ...) and the core stratagems. Each side's army rules, "
                    "detachment rules, enhancements, the datasheets' own abilities and wargear abilities, and the "
                    "factions' stratagems are not applied.";
        return n;
    }
    n.army_rules = true;
    // M153 (D-155): the rules are applied by their records since M146 (D-148); the ones that are not are listed.
    n.summary = "Army rules are on: each side's army rules, detachment rules, enhancements, abilities and stratagems are "
                "played, except the ones listed below with why. In play, the stratagem drawer (S, or the CP in the top "
                "bar) and the cards beside a decision explain them.";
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
            NoticeRule line{r.name + kind_suffix(r.key.kind), rule_reason_words(r.reason)};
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
