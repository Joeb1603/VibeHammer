#include "core/data/attachment.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

#include "core/rules/core_abilities.hpp"

namespace wh40k::core {

namespace {

std::string joined(const std::vector<std::string>& names) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) out += (i == 0 ? "" : ", ") + names[i];
    return out;
}

bool same_word(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

// One of the keywords, the datasheet's name counting as one (app 02.01.01).
bool has_one_of(const Datasheet& sheet, const std::vector<std::string>& keywords) {
    return std::any_of(keywords.begin(), keywords.end(), [&sheet](const std::string& k) {
        const auto is = [&k](const std::string& x) { return same_word(x, k); };
        return is(sheet.name) || std::any_of(sheet.keywords.begin(), sheet.keywords.end(), is);
    });
}

std::string unit_of(std::span<const Datasheet* const> sheets, std::size_t i) {
    return sheets[i]->name + " (unit " + std::to_string(i + 1) + ")";
}

// The units each unit of the list has attached to it, by index, as far as they are legal.
struct Attachments {
    std::vector<std::vector<std::size_t>> leaders;
    std::vector<std::vector<std::size_t>> supports;
    std::vector<std::vector<std::size_t>> joined;
};

// M210 (D-240, LA1): why unit i can't join unit b.
std::optional<std::string> join_problem(std::span<const Datasheet* const> sheets, const Attachments& a, std::size_t i,
                                        std::size_t b) {
    const Datasheet& unit = *sheets[i];
    if (sheets[b]->joins) {
        return "19.01 (D-240): " + unit.name + " can't join " + unit_of(sheets, b) + ", which joins a unit itself";
    }
    std::vector<const Datasheet*> leading;
    for (const std::size_t l : a.leaders[b]) leading.push_back(sheets[l]);
    for (const std::size_t l : a.supports[b]) leading.push_back(sheets[l]);
    if (std::optional<std::string> why = cannot_join(unit, *sheets[b], leading)) return why;
    for (const std::size_t x : a.joined[b]) {
        if (has_one_of(unit, unit.joins->one_of) && has_one_of(*sheets[x], unit.joins->one_of)) {
            return "19.01 (D-240): " + unit_of(sheets, b) + " has " + unit_of(sheets, x) +
                   " joined to it already: at most one " + joined(unit.joins->one_of) + " unit";
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<AttachedRole> leader_role(const Datasheet& sheet) {
    if (sheet.joins) return AttachedRole::Joined;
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

std::optional<std::string> cannot_join(const Datasheet& unit, const Datasheet& other,
                                       std::span<const Datasheet* const> leading) {
    if (!unit.joins) return "19.01 (D-240): " + unit.name + " has no rule that joins it to a unit";
    const UnitJoin& j = *unit.joins;
    if (!j.units.empty() && !has_one_of(other, j.units)) {
        return "19.01 (D-240): " + unit.name + " can't join " + other.name + " (it joins a " + joined(j.units) + " unit)";
    }
    if (!j.led_by.empty() && std::none_of(leading.begin(), leading.end(),
                                          [&j](const Datasheet* l) { return l != nullptr && has_one_of(*l, j.led_by); })) {
        return "19.01 (D-240): " + unit.name + " can't join " + other.name + " (it joins a unit led by a " +
               joined(j.led_by) + " unit)";
    }
    return std::nullopt;
}

std::optional<std::string> cannot_attach(std::span<const Datasheet* const> sheets,
                                         std::span<const std::optional<std::size_t>> attached_to, std::size_t i,
                                         std::size_t b) {
    if (!sheets[i]->joins) return cannot_lead(*sheets[i], *sheets[b]);
    std::vector<const Datasheet*> leading;
    for (std::size_t k = 0; k < sheets.size() && k < attached_to.size(); ++k) {
        if (k != i && attached_to[k] == b && sheets[k] != nullptr && !sheets[k]->joins) leading.push_back(sheets[k]);
    }
    return cannot_join(*sheets[i], *sheets[b], leading);
}

std::size_t attached_root(std::span<const std::optional<std::size_t>> attached_to, std::size_t i) {
    std::size_t at = i;
    for (std::size_t steps = 0; steps < attached_to.size() && at < attached_to.size(); ++steps) {
        if (!attached_to[at] || *attached_to[at] >= attached_to.size() || *attached_to[at] == i) break;
        at = *attached_to[at];
    }
    return at;
}

bool takes_no_part(const Datasheet& sheet, bool attached) { return sheet.joins && sheet.joins->must && !attached; }

std::vector<AttachmentProblem> attachment_problems(std::span<const Datasheet* const> sheets,
                                                   std::span<const std::optional<std::size_t>> attached_to) {
    std::vector<AttachmentProblem> out;
    const std::size_t n = std::min(sheets.size(), attached_to.size());
    Attachments a{std::vector<std::vector<std::size_t>>(n), std::vector<std::vector<std::size_t>>(n),
                  std::vector<std::vector<std::size_t>>(n)};
    const auto joins = [&](std::size_t i) { return sheets[i] != nullptr && sheets[i]->joins.has_value(); };
    // Whether the unit unit i is attached to is there (and its datasheet, whose absence is reported elsewhere).
    const auto there = [&](std::size_t i) {
        const std::size_t b = *attached_to[i];
        const std::string who = sheets[i] != nullptr ? sheets[i]->name : "unit " + std::to_string(i + 1);
        if (b >= n || b == i) {
            out.push_back({i, "19.01: " + who + " is attached to " +
                                  (b == i ? std::string("itself") : "unit " + std::to_string(b + 1) + ", which is not there")});
            return false;
        }
        return sheets[i] != nullptr && sheets[b] != nullptr;
    };
    for (std::size_t i = 0; i < n; ++i) {
        if (!attached_to[i] || joins(i) || !there(i)) continue;
        const std::size_t b = *attached_to[i];
        if (const auto why = cannot_lead(*sheets[i], *sheets[b])) {
            out.push_back({i, *why});
            continue;
        }
        if (attached_to[b]) {
            out.push_back({i, "19.01 (D-109): " + unit_of(sheets, b) +
                                  " is attached to another unit, so it can't be a bodyguard unit"});
            continue;
        }
        const AttachedRole role = *leader_role(*sheets[i]);
        std::vector<std::size_t>& slot = role == AttachedRole::Leader ? a.leaders[b] : a.supports[b];
        // M210 (D-240, LA2): "This unit can have up to two Leader units attached to it, provided no more than one of those
        // units is a COMMAND SQUAD unit".
        const LeaderLimit* limit = role == AttachedRole::Leader && sheets[b]->leaders ? &*sheets[b]->leaders : nullptr;
        if (slot.size() >= static_cast<std::size_t>(limit != nullptr ? limit->up_to : 1)) {
            const std::string has = std::string(role == AttachedRole::Leader ? "24.22" : "24.34") + ": " + unit_of(sheets, b);
            out.push_back({i, limit != nullptr
                                  ? has + " already has " + std::to_string(slot.size()) +
                                        " leader units attached: it can have up to " + std::to_string(limit->up_to) + " (D-240)"
                                  : has + " already has a " + (role == AttachedRole::Leader ? "leader" : "support") +
                                        " unit attached (" + sheets[slot.front()]->name + ", unit " +
                                        std::to_string(slot.front() + 1) +
                                        "): each bodyguard unit can have one leader and one support unit"});
            continue;
        }
        if (limit != nullptr && has_one_of(*sheets[i], limit->one_of)) {
            const auto other = std::find_if(slot.begin(), slot.end(),
                                            [&](std::size_t x) { return has_one_of(*sheets[x], limit->one_of); });
            if (other != slot.end()) {
                out.push_back({i, "24.22 (D-240): " + unit_of(sheets, b) + " has " + unit_of(sheets, *other) +
                                      " attached already: no more than one of its leader units can be a " +
                                      joined(limit->one_of) + " unit"});
                continue;
            }
        }
        slot.push_back(i);
    }
    // M210 (D-240, LA1): the joined units, once every leader's unit is known.
    for (std::size_t i = 0; i < n; ++i) {
        if (!attached_to[i] || !joins(i) || !there(i)) continue;
        if (std::optional<std::string> why = join_problem(sheets, a, i, *attached_to[i])) {
            out.push_back({i, std::move(*why)});
            continue;
        }
        a.joined[*attached_to[i]].push_back(i);
    }
    for (std::size_t i = 0; i < n; ++i) {
        if (attached_to[i] || !joins(i) || !sheets[i]->joins->must) continue;
        for (std::size_t b = 0; b < n; ++b) {
            if (b == i || sheets[b] == nullptr || join_problem(sheets, a, i, b)) continue;
            out.push_back({i, "19.01 (D-240): " + sheets[i]->name + " must join a unit it can join (" +
                                  unit_of(sheets, b) + ")"});
            break;
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const AttachmentProblem& x, const AttachmentProblem& y) { return x.unit < y.unit; });
    return out;
}

}  // namespace wh40k::core
