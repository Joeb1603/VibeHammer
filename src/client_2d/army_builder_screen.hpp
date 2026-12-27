#pragma once

// M75 (D-082 part 1): the army builder's screen over ArmyBuilder (the raylib- and ImGui-free logic). D-190 part 33: laid
// out as the mockup: one side's list at a time in three columns (the roster and its units, the selected unit, the
// datasheets to add), edited in place; "Use this list" goes back to the New battle page, which has the battle's own
// options. Display and input only (D-024): every rule comes from core through ArmyBuilder.

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "army_builder.hpp"
#include "builder_view.hpp"

namespace wh40k::client {

// What the player chose on the screen this frame.
struct BuilderRequest {
    enum class Kind { None, Done };  // Done: back to the New battle page with the lists as they are
    Kind kind = Kind::None;
    std::optional<std::pair<core::Side, std::size_t>> datasheet;  // "Datasheet" clicked for that unit
};

class ArmyBuilderScreen {
public:
    // When the screen opens: re-reads the army folders and clears the last message.
    void open(ArmyBuilder& builder);
    // Draws the screen over the whole window. `status` is shown at the bottom. `covered`: a window lies over the screen
    // (the datasheet), so the keys are that window's.
    BuilderRequest draw(ArmyBuilder& builder, const std::string& status, bool covered);

    // A refusal for the bottom of the screen (until the next edit's message).
    void set_message(std::string message) { say(std::move(message), true); }
    // For screenshots (--open-slot): open that slot's combo (group, slot) of the selected unit in the next frame.
    void open_slot(std::size_t group, std::size_t slot) { open_slot_ = std::pair{group, slot}; }
    // M140 (D-142), for screenshots: a side's list with that search in the add-unit column (--open-add), or its
    // detachment list opened (--open-detachments), in the next frame.
    void open_add(core::Side side, std::string search);
    void open_detachments(core::Side side) { open_detachments_ = side; }

private:
    // What the columns show, made again only when the lists, the selection or the filter change (an enhancement's
    // choices each check a whole list).
    struct Views {
        core::ArmyList list;
        std::array<std::vector<BuilderProblem>, 2> problems;
        core::BattleSize size = core::BattleSize::Incursion;
        bool army_rules = true;
        core::Side side = core::Side::A;
        std::optional<std::size_t> unit;
        AddUnitFilter filter;

        RosterView roster;
        std::vector<UnitRow> rows;
        std::vector<BuilderProblem> unverified;
        CoverageView coverage;
        ListVerdict verdict;
        std::vector<EnhancementOptionView> enhancements;
        std::vector<UnitRuleLine> rules;
        std::vector<AddGroup> add;
        std::vector<std::string> filters;
    };
    void sync_views(const ArmyBuilder& b);

    void draw_top(ArmyBuilder& b, float height, BuilderRequest& out);
    void draw_lists_menu(ArmyBuilder& b, core::Side side);
    void draw_import_menu(ArmyBuilder& b, core::Side side);     // M141 (D-143)
    void draw_save_question(ArmyBuilder& b, core::Side side);   // D-183
    void draw_roster(ArmyBuilder& b, core::Side side);          // M140 (D-142)
    void draw_faction_choices(ArmyBuilder& b, core::Side side);
    void draw_detachment_choices(ArmyBuilder& b, core::Side side);
    void draw_units(ArmyBuilder& b, core::Side side);
    void draw_verdict(ArmyBuilder& b, core::Side side);
    void draw_editor(ArmyBuilder& b, core::Side side, BuilderRequest& out);
    void draw_models(ArmyBuilder& b, core::Side side, std::size_t unit);
    void draw_group(ArmyBuilder& b, core::Side side, std::size_t unit, std::size_t group, const GroupView& g,
                    const ModelTypeView& type, int type_groups);
    void draw_mark(ArmyBuilder& b, core::Side side, std::size_t unit);  // M162 (D-168)
    void draw_enhancement(ArmyBuilder& b, core::Side side, std::size_t unit);
    void draw_before_battle(ArmyBuilder& b, core::Side side, std::size_t unit);
    void draw_rules(const ArmyBuilder& b);
    void draw_add(ArmyBuilder& b, core::Side side);

    // An edit asked for this frame, done once everything is drawn (what is on screen is this frame's list).
    void later(std::function<void()> edit) { edit_ = std::move(edit); }
    void note(const std::optional<std::string>& refusal);
    void say(std::string message, bool bad);
    void save(ArmyBuilder& b, core::Side side);
    void import(ArmyBuilder& b, core::Side side, const std::string& path);

    std::string message_;  // the last refused edit, or what the last Save / Load did
    bool message_bad_ = false;
    std::function<void()> edit_;
    std::optional<Views> views_;
    std::array<char, 96> name_{};  // the army name field while edited
    bool name_active_ = false;
    std::array<char, 64> search_{};
    std::string filter_keyword_;
    bool addable_only_ = false;
    // The bottom right of the Lists and Import buttons, where their menus open (screen pixels).
    std::array<std::pair<float, float>, 2> menu_at_{};
    std::array<char, 260> import_path_{};  // M141 (D-143): Import's typed path
    std::optional<std::pair<std::size_t, std::size_t>> open_slot_;
    std::optional<core::Side> open_add_;
    std::optional<core::Side> open_detachments_;
};

}  // namespace wh40k::client
