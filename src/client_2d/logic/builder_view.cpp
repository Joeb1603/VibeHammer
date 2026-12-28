#include "builder_view.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <utility>

#include "core/data/army_list.hpp"
#include "core/data/datasheet.hpp"
#include "new_battle.hpp"
#include "word_case.hpp"

namespace wh40k::client {
namespace {

using core::Side;

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// Keywords are compared without their case: the data writes "Infantry", the rules INFANTRY.
bool keyword_in(const std::vector<std::string>& keywords, const std::string& keyword) {
    const std::string want = upper(keyword);
    return std::any_of(keywords.begin(), keywords.end(), [&](const std::string& k) { return upper(k) == want; });
}

std::string counted(std::size_t n, const std::string& one, const std::string& many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

// The types the add-unit list is grouped by, in order: a datasheet goes under the first it has.
constexpr std::pair<const char*, const char*> kTypes[] = {
    {"Battleline", "BATTLELINE"}, {"Character", "CHARACTERS"},          {"Dedicated Transport", "TRANSPORTS"},
    {"Fortification", "FORTIFICATIONS"}, {"Aircraft", "AIRCRAFT"},      {"Vehicle", "VEHICLES"},
    {"Monster", "MONSTERS"},      {"Mounted", "MOUNTED"},               {"Infantry", "INFANTRY"},
    {"Beast", "BEASTS"},          {"Swarm", "SWARMS"}};
constexpr const char* kOtherType = "OTHER";
constexpr const char* kAllyType = "ALLIES";

// The largest unit's points, as the smallest's in `view` are counted (D-200: an ally's own price).
int largest_points(const ArmyBuilder& b, const AddUnitView& view) {
    if (!view.loads || view.points <= 0) return 0;
    try {
        const core::Datasheet sheet = b.resolver()(view.unit_file);
        if (!sheet.list_building) return 0;
        const core::ListBuilding& lb = *sheet.list_building;
        const std::vector<core::PointsBracket>& brackets =
            !view.points_note.empty() && lb.allied ? lb.allied->points : lb.points;
        return brackets.empty() ? 0 : brackets.back().points;
    } catch (const std::exception&) {
        return 0;  // the view says why it doesn't load
    }
}

}  // namespace

std::string builder_unit_name(const ArmyBuilder& b, Side side, std::size_t unit) {
    const core::ArmyList& list = b.list(side);
    if (unit >= list.units.size()) return {};
    const auto same = std::count_if(list.units.begin(), list.units.end(), [&](const core::ArmyUnit& u) {
        return u.unit_file == list.units[unit].unit_file;
    });
    if (same > 1) return b.unit_label(side, unit);
    const std::optional<core::Datasheet> sheet = b.datasheet(side, unit);
    return sheet ? sheet->name : b.unit_label(side, unit);
}

std::string problem_line(const ArmyBuilder& b, Side side, const BuilderProblem& problem) {
    const std::string text = problem_line(problem.text);
    if (!problem.unit || *problem.unit >= b.list(side).units.size()) return text;
    const std::optional<core::Datasheet> sheet = b.datasheet(side, *problem.unit);
    if (sheet && text.starts_with(sheet->name)) return text;
    return builder_unit_name(b, side, *problem.unit) + ": " + text;
}

std::vector<UnitRow> unit_rows(const ArmyBuilder& b, Side side, const std::vector<BuilderProblem>& problems) {
    const core::ArmyList& list = b.list(side);
    std::vector<UnitRow> out;
    for (std::size_t i = 0; i < list.units.size(); ++i) {
        const core::ArmyUnit& u = list.units[i];
        UnitRow row;
        row.name = builder_unit_name(b, side, i);
        if (const int models = b.models(side, i); models > 1) row.name += " \u00d7" + std::to_string(models);
        row.warlord = list.roster && list.roster->warlord && list.roster->warlord->unit == i;
        const auto note = [&row](const std::string& text) { row.notes += (row.notes.empty() ? "" : " \u00b7 ") + text; };
        if (u.attached_to && *u.attached_to < list.units.size()) {
            note((b.joins_another(side, i) ? "joined to " : "leads ") + builder_unit_name(b, side, *u.attached_to));
        }
        if (u.enhancement) note(u.enhancement->name);
        if (u.mark) note(title_words(*u.mark));
        if (u.embarked_in && *u.embarked_in < list.units.size()) note("in " + builder_unit_name(b, side, *u.embarked_in));
        if (b.in_reserves(side, i)) note("reserves");
        row.points = b.unit_points(side, i);
        for (const BuilderProblem& p : problems) {
            if (p.unit == i) row.problems.push_back(problem_line(p.text));
        }
        out.push_back(std::move(row));
    }
    return out;
}

ListVerdict list_verdict(const std::vector<BuilderProblem>& problems, const std::vector<BuilderProblem>& unverified,
                         const CoverageView& c) {
    ListVerdict v;
    if (!problems.empty()) {
        v.tone = ListVerdict::Tone::Bad;
        v.text = counted(problems.size(), "thing to fix before this list can be played.",
                         "things to fix before this list can be played.");
        return v;
    }
    // Lists, not names: each is in the hover.
    const std::size_t rules = c.army_rules.size() + c.abilities.size() + c.detachment_rules.size() +
                              c.enhancements.size() + c.stratagems.size();
    v.text = unverified.empty() ? "The list is legal" : "The list can be played";
    if (c.army_rules_off) {
        v.text += "; army rules are switched off for this battle.";
        v.tone = ListVerdict::Tone::Note;
    } else if (rules == 0) {
        v.text += ", and the engine plays every army rule in it.";
    } else {
        v.text += "; " + counted(rules, "of its rules isn't", "of its rules aren't") + " played yet.";
        v.tone = ListVerdict::Tone::Note;
    }
    if (!unverified.empty()) {
        v.text += " " + counted(unverified.size(), "limit", "limits") + " couldn't be checked.";
        v.tone = ListVerdict::Tone::Note;
    }
    return v;
}

std::vector<UnitRuleLine> unit_rule_lines(const core::SideInventory& inventory, const ArmyBuilder& b, Side side,
                                          std::size_t unit) {
    const std::optional<core::Datasheet> sheet = b.datasheet(side, unit);
    std::vector<UnitRuleLine> out;
    if (!sheet) return out;
    const std::optional<core::ArmyEnhancement>& own = b.list(side).units[unit].enhancement;
    // The army's rules first, as in the mockup, then the unit's own.
    constexpr std::array kOrder{core::RuleKind::ArmyRule,        core::RuleKind::DetachmentRule,
                                core::RuleKind::Enhancement,     core::RuleKind::DatasheetAbility,
                                core::RuleKind::WargearAbility,  core::RuleKind::CoreAbility};
    for (const core::RuleKind kind : kOrder) {
        for (const core::InventoryRule& r : inventory.rules) {
            if (r.key.kind != kind) continue;
            if (kind == core::RuleKind::Enhancement) {
                if (!own || own->name != r.name) continue;
            } else if (kind != core::RuleKind::DetachmentRule &&
                       std::find(r.units.begin(), r.units.end(), sheet->name) == r.units.end()) {
                continue;
            }
            UnitRuleLine line{r.name, {}, r.status, problem_line(r.reason)};
            if (kind == core::RuleKind::ArmyRule) line.from = "army rule";
            if (kind == core::RuleKind::DetachmentRule) line.from = "detachment";
            if (kind == core::RuleKind::Enhancement) line.from = "enhancement";
            if (kind == core::RuleKind::WargearAbility) line.from = "wargear";
            if (kind == core::RuleKind::CoreAbility) line.from = "core";
            const bool twice = std::any_of(out.begin(), out.end(), [&](const UnitRuleLine& x) {
                return x.name == line.name && x.from == line.from && x.status == line.status;
            });
            if (!twice) out.push_back(std::move(line));
        }
    }
    return out;
}

std::string rule_status_words(core::RuleStatus status) {
    if (core::is_applied(status)) return "played by the engine";
    return status == core::RuleStatus::NotInPlay ? "not in play in this army" : "not played yet";
}

std::string no_enhancement_reason(const ArmyBuilder& b, Side side, std::size_t unit,
                                  const std::vector<EnhancementOptionView>& options) {
    if (options.size() > 1 || b.list(side).units[unit].enhancement) return {};
    if (!b.has_roster(side)) return "Muster the list as a roster to give enhancements.";
    if (b.list(side).roster->detachments.empty()) return "Choose a detachment first: it gives the enhancements.";
    const std::optional<core::Datasheet> sheet = b.datasheet(side, unit);
    if (sheet && !keyword_in(sheet->keywords, "Character")) {
        return builder_unit_name(b, side, unit) + " can't take one: only a CHARACTER unit can.";
    }
    return "The chosen detachments give none this unit can take.";
}

std::vector<AddGroup> add_groups(const ArmyBuilder& b, Side side, const AddUnitFilter& filter) {
    const bool allies_only = filter.keyword == kAlliesFilter;
    AddUnitFilter asked = filter;
    if (allies_only) asked.keyword.clear();
    const int left = core::battle_size_points(b.battle_size()) - b.points(side);
    const std::string army = b.has_roster(side) ? b.list(side).roster->army_faction : std::string();
    std::vector<AddGroup> groups;
    for (const auto& type : kTypes) groups.push_back(AddGroup{type.second, {}});
    groups.push_back(AddGroup{kOtherType, {}});
    groups.push_back(AddGroup{kAllyType, {}});
    for (AddUnitView& v : b.add_list(side, asked)) {
        AddRow row;
        row.ally = v.loads && !army.empty() && !keyword_in(v.keywords, army);
        if (allies_only && !row.ally) continue;
        const int most = largest_points(b, v);
        row.points = v.points <= 0 ? "-" : std::to_string(v.points);
        if (v.points > 0 && most > v.points) row.points += "\u2013" + std::to_string(most);
        if (!v.loads) {
            row.short_reason = "can't be played yet";
        } else if (v.refusal && v.limit > 0 && v.copies >= v.limit) {
            row.short_reason = "limit reached";
        } else if (v.refusal) {
            // D-079's refusals are the engine's (no list data, no playable unit), the others the army's (25.04).
            row.short_reason = v.refusal->starts_with("D-079") ? "can't be added yet" : "not in this army";
        }
        row.over = !v.refusal && v.points > left;
        std::size_t at = std::size(kTypes);  // OTHER
        if (row.ally) {
            at = std::size(kTypes) + 1;
        } else {
            for (std::size_t t = 0; t < std::size(kTypes); ++t) {
                if (keyword_in(v.keywords, kTypes[t].first)) {
                    at = t;
                    break;
                }
            }
        }
        row.view = std::move(v);
        groups[at].rows.push_back(std::move(row));
    }
    std::erase_if(groups, [](const AddGroup& g) { return g.rows.empty(); });
    return groups;
}

std::string filter_chip(const std::string& keyword) {
    if (keyword == "Battleline" || keyword == "Infantry" || keyword == "Mounted" || keyword == "Fly") return keyword;
    if (keyword == "Epic Hero") return "Epic Heroes";
    return keyword + "s";
}

std::string kept_filter(const std::string& keyword, const std::vector<std::string>& offered, bool roster) {
    const bool kept = keyword == kAlliesFilter ? roster : std::find(offered.begin(), offered.end(), keyword) != offered.end();
    return kept ? keyword : std::string();
}

bool is_choice(const SlotView& slot) { return slot.options.size() > 1 || !slot.chosen; }

std::vector<std::string> fixed_weapons(const GroupView& group) {
    std::vector<std::string> out = group.weapons;
    for (const SlotView& slot : group.slots) {
        if (!is_choice(slot) || !slot.chosen) continue;
        // One of each it gives: a model can have the same weapon fixed too.
        for (const std::string& weapon : slot.options[*slot.chosen].weapons) {
            if (const auto it = std::find(out.begin(), out.end(), weapon); it != out.end()) out.erase(it);
        }
    }
    return out;
}

std::string group_badge(const GroupView& group, const ModelTypeView& type) {
    if (group.count != 1 || type.max != 1) return std::to_string(group.count);
    const std::size_t space = type.name.find_last_of(' ');
    const std::string last = space == std::string::npos ? type.name : type.name.substr(space + 1);
    // A letter of the plain alphabet only: a longer character would be cut in half.
    if (last.empty() || !std::isalpha(static_cast<unsigned char>(last.front()))) return "1";
    return upper(last.substr(0, 1));
}

}  // namespace wh40k::client
