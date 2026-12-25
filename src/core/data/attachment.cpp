#include "core/data/attachment.hpp"

#include <algorithm>
#include <string>

#include "core/rules/core_abilities.hpp"

namespace wh40k::core {

namespace {

std::string joined(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) out += (i == 0 ? "" : ", ") + names[i];
    return out;
}

}  // namespace

std::optional<AttachedRole> leader_role(const Datasheet& sheet) {
    if (has_core_ability<unit_ability::Leader>(sheet.abilities)) return AttachedRole::Leader;
    if (has_core_ability<unit_ability::Support>(sheet.abilities)) return AttachedRole::Support;
    return std::nullopt;
}

Datasheet as_support(const Datasheet& sheet) {
    Datasheet out = sheet;
    for (AbilityText& a : out.abilities) {
        if (a.ability && std::holds_alternative<unit_ability::Leader>(*a.ability)) a = make_ability_text("Support", a.text);
    }
    return out;
}

std::optional<std::string> cannot_lead(const Datasheet& leader, const Datasheet& bodyguard) {
    if (!leader_role(leader)) {
        return "19.01: " + leader.name + " has neither Leader (24.22) nor Support (24.34), so it leads no unit";
    }
    if (std::find(leader.bodyguards.begin(), leader.bodyguards.end(), bodyguard.name) == leader.bodyguards.end()) {
        return "19.01: " + leader.name + " can't lead " + bodyguard.name +
               (leader.bodyguards.empty() ? std::string(" (its datasheet lists no bodyguard units)")
                                          : " (it can lead " + joined(leader.bodyguards) + ")");
    }
    return std::nullopt;
}

std::vector<AttachmentProblem> attachment_problems(std::span<const Datasheet* const> sheets,
                                                   std::span<const std::optional<std::size_t>> attached_to) {
    std::vector<AttachmentProblem> out;
    const std::size_t n = std::min(sheets.size(), attached_to.size());
    std::vector<std::optional<std::size_t>> leader_of(n);   // each bodyguard's leader, by index
    std::vector<std::optional<std::size_t>> support_of(n);  // and its support
    for (std::size_t i = 0; i < n; ++i) {
        if (!attached_to[i]) continue;
        const std::size_t b = *attached_to[i];
        const std::string who = sheets[i] != nullptr ? sheets[i]->name : "unit " + std::to_string(i + 1);
        if (b >= n || b == i) {
            out.push_back({i, "19.01: " + who + " is attached to " +
                                  (b == i ? std::string("itself") : "unit " + std::to_string(b + 1) + ", which is not there")});
            continue;
        }
        if (sheets[i] == nullptr || sheets[b] == nullptr) continue;  // an unknown datasheet is reported elsewhere
        if (const auto why = cannot_lead(*sheets[i], *sheets[b])) {
            out.push_back({i, *why});
            continue;
        }
        if (attached_to[b]) {
            out.push_back({i, "19.01 (D-109): " + sheets[b]->name + " (unit " + std::to_string(b + 1) +
                                  ") is attached to another unit, so it can't be a bodyguard unit"});
            continue;
        }
        const AttachedRole role = *leader_role(*sheets[i]);
        std::optional<std::size_t>& slot = role == AttachedRole::Leader ? leader_of[b] : support_of[b];
        if (slot) {
            out.push_back({i, std::string(role == AttachedRole::Leader ? "24.22" : "24.34") + ": " + sheets[b]->name +
                                  " (unit " + std::to_string(b + 1) + ") already has a " +
                                  (role == AttachedRole::Leader ? "leader" : "support") + " unit attached (" +
                                  sheets[*slot]->name + ", unit " + std::to_string(*slot + 1) +
                                  "): each bodyguard unit can have one leader and one support unit"});
            continue;
        }
        slot = i;
    }
    return out;
}

}  // namespace wh40k::core
