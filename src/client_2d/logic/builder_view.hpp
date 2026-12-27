#pragma once

// D-190 part 33, the mockups' army builder: what its columns show of one side's list (the unit rows, whether the list is
// legal and played in full, the rules a unit brings, the add-unit list by type). Words and lists only, over ArmyBuilder:
// no raylib or ImGui, and every rule from core through the builder (D-024).

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "army_builder.hpp"
#include "core/types/ids.hpp"

namespace wh40k::client {

// A unit's name on this screen: its datasheet's, numbered only where the list has the datasheet more than once (the
// number is its place in the list, as the board's tags).
[[nodiscard]] std::string builder_unit_name(const ArmyBuilder& builder, core::Side side, std::size_t unit);

struct UnitRow {
    std::string name;     // "Havocs \u00d75", "Legionaries 3 \u00d710"
    bool warlord = false;
    std::string notes;    // "leads Legionaries 2 \u00b7 reserves"; empty: none
    int points = 0;
    std::vector<std::string> problems;  // its own, without the rules' numbers
    friend bool operator==(const UnitRow&, const UnitRow&) = default;
};
[[nodiscard]] std::vector<UnitRow> unit_rows(const ArmyBuilder& builder, core::Side side,
                                             const std::vector<BuilderProblem>& problems);
// A problem in one line without its rule's number, after its unit's name unless its words already begin with the
// datasheet's.
[[nodiscard]] std::string problem_line(const ArmyBuilder& builder, core::Side side, const BuilderProblem& problem);

// The box under the units: whether the list is legal, and whether the engine plays every rule in it.
struct ListVerdict {
    enum class Tone { Good, Note, Bad };
    Tone tone = Tone::Good;
    std::string text;
    friend bool operator==(const ListVerdict&, const ListVerdict&) = default;
};
[[nodiscard]] ListVerdict list_verdict(const std::vector<BuilderProblem>& problems,
                                       const std::vector<BuilderProblem>& unverified, const CoverageView& coverage);

// A rule the unit brings to the battle, and whether a battle with army rules on plays it.
struct UnitRuleLine {
    std::string name;
    std::string from;  // "army rule", "detachment", "enhancement", "wargear"; empty: the datasheet's own
    core::RuleStatus status = core::RuleStatus::NotApplied;
    std::string reason;  // the inventory's, without the decision's number
    friend bool operator==(const UnitRuleLine&, const UnitRuleLine&) = default;
};
[[nodiscard]] std::vector<UnitRuleLine> unit_rule_lines(const core::SideInventory& inventory, const ArmyBuilder& builder,
                                                        core::Side side, std::size_t unit);
[[nodiscard]] std::string rule_status_words(core::RuleStatus status);  // "played by the engine", ...

// Why the unit can't take an enhancement, in a sentence ("Havocs can't take one: they aren't a CHARACTER."); empty when
// it has one to choose.
[[nodiscard]] std::string no_enhancement_reason(const ArmyBuilder& builder, core::Side side, std::size_t unit,
                                                const std::vector<EnhancementOptionView>& options);

// One datasheet of the add-unit list.
struct AddRow {
    AddUnitView view;
    std::string points;  // "90", "90\u2013180" (its smallest and largest unit), "-" when it can't be priced
    std::string short_reason;  // "limit reached", "not in this army", "can't be played yet"; empty: it can be added
    bool over = false;         // it can be added, but its smallest unit takes the list over the battle size's points
    bool ally = false;         // without the army faction's keyword (25.04's allies)
};
struct AddGroup {
    std::string title;  // "BATTLELINE", "CHARACTERS", ..., "ALLIES"
    std::vector<AddRow> rows;
};
// The add-unit list by type, an ally only under "ALLIES". `keyword`: one of add_filter_keywords, kAlliesFilter, or empty.
inline constexpr const char* kAlliesFilter = "Allies";
[[nodiscard]] std::vector<AddGroup> add_groups(const ArmyBuilder& builder, core::Side side, const AddUnitFilter& filter);

// A filter chip's words for an add_filter_keywords keyword: "Character" -> "Characters", "Battleline" as it is.
[[nodiscard]] std::string filter_chip(const std::string& keyword);

// The filter kept for a list: `keyword` while its chips offer it, else empty (all). The two sides share the chips, and a
// faction has its own.
[[nodiscard]] std::string kept_filter(const std::string& keyword, const std::vector<std::string>& offered, bool roster);

// A wargear slot with something to choose, or whose weapons don't fit: shown as a choice.
[[nodiscard]] bool is_choice(const SlotView& slot);
// The group's weapons that its choices don't give: its fixed ones and those of slots with one option.
[[nodiscard]] std::vector<std::string> fixed_weapons(const GroupView& group);

// A loadout group's badge: its model count, or the initial of a lone leader type's last word ("Havoc Champion": "C").
[[nodiscard]] std::string group_badge(const GroupView& group, const ModelTypeView& type);

}  // namespace wh40k::client
