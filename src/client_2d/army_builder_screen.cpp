#include "army_builder_screen.hpp"

#include <imgui.h>
#include <imgui_internal.h>  // ImHashStr: a combo popup's id, for the screenshot flags; ClosePopupToLevel: Escape

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "app.hpp"
#include "logic/new_battle.hpp"
#include "theme.hpp"
#include "word_case.hpp"

namespace wh40k::client {
namespace {

using core::Side;
namespace fs = std::filesystem;
namespace theme = app::theme;

const char* side_name(Side side) { return side == Side::A ? "Side A" : "Side B"; }
const ImVec4& side_ink(Side side) { return side == Side::A ? theme::kSideA : theme::kSideB; }
std::string file_name(const std::string& path) { return fs::path(path).filename().string(); }

std::string option_label(const OptionView& o) {
    return o.points != 0 ? o.name + " (+" + std::to_string(o.points) + " pts)" : o.name;
}

void small_arrow(const ImVec2& c) {
    const float r = ImGui::GetFontSize() * 0.24f;
    ImGui::GetWindowDrawList()->AddTriangleFilled(ImVec2(c.x - r, c.y - r * 0.6f), ImVec2(c.x + r, c.y - r * 0.6f),
                                                  ImVec2(c.x, c.y + r * 0.7f), theme::ink(theme::kTextDim, 0.8f));
}

// A combo that reads as a value until the mouse is over it ("Warlord  Chaos Lord"): no frame, a small arrow.
bool begin_value(const char* id, const std::string& shown, float width, const ImVec4& colour) {
    const float em = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(width);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, theme::kHover);
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
    const std::string text = app::fit_one_line(shown, width - em * 1.6f);
    const bool open = ImGui::BeginCombo(id, text.c_str(), ImGuiComboFlags_NoArrowButton | ImGuiComboFlags_HeightLargest);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    if (!open) small_arrow(ImVec2(at.x + width - em * 0.6f, at.y + ImGui::GetFrameHeight() * 0.5f));
    return open;
}

// A framed combo, its value cut to fit, with the same small arrow.
bool begin_choice(const char* id, const std::string& shown, float width) {
    const float em = ImGui::GetFontSize();
    ImGui::SetNextItemWidth(width);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushStyleColor(ImGuiCol_FrameBg, theme::kBg);
    const std::string text = app::fit_one_line(shown, width - em * 2.0f);
    const bool open = ImGui::BeginCombo(id, text.c_str(), ImGuiComboFlags_NoArrowButton | ImGuiComboFlags_HeightLarge);
    ImGui::PopStyleColor();
    if (!open) small_arrow(ImVec2(at.x + width - em * 0.8f, at.y + ImGui::GetFrameHeight() * 0.5f));
    return open;
}

// The last item's tooltip, its lines wrapped at `ems` font sizes: TextWrapped alone would wrap at a new tooltip's own
// width, which starts at nothing. Ended by end_text_tooltip.
bool begin_text_tooltip(float ems = 28.0f) {
    if (!theme::begin_item_tooltip(ems)) return false;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * ems);
    return true;
}
void end_text_tooltip() {
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// A refused choice's reason, or its text, in the last item's tooltip.
void refusal_tooltip(const std::optional<std::string>& refusal) {
    if (!refusal || !begin_text_tooltip(30.0f)) return;
    ImGui::TextColored(theme::kBad, "%s", problem_line(*refusal).c_str());
    end_text_tooltip();
}

// A filter chip: outlined, brighter when chosen.
bool chip(const char* text, bool chosen) {
    const float em = ImGui::GetFontSize();
    ImGui::PushStyleColor(ImGuiCol_Button, chosen ? theme::kHover : theme::kPanel);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::kHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kRaised);
    ImGui::PushStyleColor(ImGuiCol_Border, chosen ? theme::kTextDim : theme::kLine);
    ImGui::PushStyleColor(ImGuiCol_Text, chosen ? theme::kText : theme::kTextDim);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    const bool pressed = ImGui::Button(text, ImVec2(ImGui::CalcTextSize(text).x + em * 1.2f, em * 1.9f));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    return pressed;
}
float chip_width(const char* text) { return ImGui::CalcTextSize(text).x + ImGui::GetFontSize() * 1.2f; }

// The count stepper's little buttons.
bool step(const char* id, const char* sign, bool enabled) {
    const float em = ImGui::GetFontSize();
    ImGui::PushStyleColor(ImGuiCol_Button, theme::kBg);
    ImGui::PushStyleColor(ImGuiCol_Border, theme::kLine);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 0.0f));
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::Button((std::string(sign) + id).c_str(), ImVec2(em * 1.4f, em * 1.4f));
    ImGui::EndDisabled();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    return pressed;
}

float wrapped_height(const std::string& text, float width) {
    return ImGui::CalcTextSize(text.c_str(), nullptr, false, width).y;
}

void open_combo(const char* id) { ImGui::OpenPopup(ImHashStr("##ComboPopup", 0, ImGui::GetID(id))); }

}  // namespace

void ArmyBuilderScreen::open(ArmyBuilder& builder) {
    builder.refresh_files();
    message_.clear();
    name_active_ = false;
    views_.reset();
}

void ArmyBuilderScreen::open_add(Side side, std::string search) {
    open_add_ = side;
    std::snprintf(search_.data(), search_.size(), "%s", search.c_str());
}

void ArmyBuilderScreen::say(std::string message, bool bad) {
    message_ = std::move(message);
    message_bad_ = bad;
}

void ArmyBuilderScreen::note(const std::optional<std::string>& refusal) {
    say(refusal ? problem_line(*refusal) : std::string(), true);  // a done edit clears the last refusal
}

void ArmyBuilderScreen::sync_views(const ArmyBuilder& b) {
    const Side side = b.selected_side();
    std::array<std::vector<BuilderProblem>, 2> problems{b.problems(Side::A), b.problems(Side::B)};
    const bool list_kept = views_ && views_->side == side && views_->list == b.list(side) && views_->problems == problems &&
                           views_->size == b.battle_size() && views_->army_rules == b.army_rules();
    const bool unit_kept = list_kept && views_->unit == b.selected_unit();
    if (unit_kept && views_->filter == AddUnitFilter{search_.data(), filter_keyword_, addable_only_}) return;
    if (!list_kept) {
        views_.emplace();
        Views& v = *views_;
        v.list = b.list(side);
        v.problems = std::move(problems);
        v.size = b.battle_size();
        v.army_rules = b.army_rules();
        v.side = side;
        v.roster = b.roster_view(side);
        v.rows = unit_rows(b, side, v.problems[core::side_index(side)]);
        v.unverified = b.unverified(side);
        v.coverage = b.coverage(side);
        v.verdict = list_verdict(v.problems[core::side_index(side)], v.unverified, v.coverage);
        v.filters = b.add_filter_keywords(side);
        // The other side's list or faction may not have the chip chosen for the last one.
        filter_keyword_ = kept_filter(filter_keyword_, v.filters, b.has_roster(side));
    }
    Views& v = *views_;
    const AddUnitFilter filter{search_.data(), filter_keyword_, addable_only_};
    if (!unit_kept) {
        v.unit = b.selected_unit();
        v.enhancements.clear();
        v.rules.clear();
        if (v.unit && *v.unit < v.list.units.size()) {
            v.enhancements = b.enhancement_options(side, *v.unit);
            try {
                v.rules = unit_rule_lines(b.inventory(side), b, side, *v.unit);
            } catch (const std::exception&) {
                // a datasheet that can't be read: the list's problems say so
            }
        }
    }
    if (!list_kept || v.filter != filter) {
        v.filter = filter;
        v.add = add_groups(b, side, filter);
    }
}

BuilderRequest ArmyBuilderScreen::draw(ArmyBuilder& b, const std::string& status, bool covered) {
    const ImGuiIO& io = ImGui::GetIO();
    const float em = ImGui::GetFontSize();
    BuilderRequest out;
    edit_ = nullptr;
    if (open_add_) {
        if (b.selected_side() != *open_add_) b.select(*open_add_, std::nullopt);
        open_add_.reset();
    }
    if (open_detachments_ && b.selected_side() != *open_detachments_) b.select(*open_detachments_, std::nullopt);
    if (open_detachments_ && !b.has_roster(*open_detachments_)) open_detachments_.reset();  // no detachments to open
    const Side side = b.selected_side();
    // The middle column always shows a unit while the list has one.
    const std::size_t units = b.list(side).units.size();
    if (units > 0 && (!b.selected_unit() || *b.selected_unit() >= units)) b.select(side, 0);
    sync_views(b);

    // The keys: Escape closes a menu first, then the screen; Enter uses the list; Up and Down move along the units.
    const bool popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup);
    if (!covered && !io.WantTextInput) {
        if (popup) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ImGui::ClosePopupToLevel(0, false);
        } else if (!ImGui::IsAnyItemActive()) {
            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
                ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
                out.kind = BuilderRequest::Kind::Done;
            }
            const std::size_t at = b.selected_unit().value_or(0);
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow) && at + 1 < units) later([&b, side, at] { b.select(side, at + 1); });
            if (ImGui::IsKeyPressed(ImGuiKey_UpArrow) && at > 0) later([&b, side, at] { b.select(side, at - 1); });
        }
    }

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoTitleBar |
                                        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar |
                                        ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::kPanel);
    ImGui::Begin("##builder", nullptr, kFlags);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    const float w = io.DisplaySize.x;
    const float top = std::round(em * 3.6f);
    draw_top(b, top, out);
    const std::string& line = !status.empty() ? status : message_;
    const float foot = line.empty() ? 0.0f : std::round(em * 2.2f);
    const float h = io.DisplaySize.y - top - foot;
    // In a small window or at a large UI scale the side columns give way, so the unit's keeps a third of the width.
    const float left_w = std::round(std::clamp(em * 20.0f, w * 0.225f, w * 0.3f));
    const float right_w = std::round(std::clamp(em * 24.0f, w * 0.3f, w * 0.36f));
    const auto column = [&](const char* id, float x, float width, const ImVec4& colour, auto&& body) {
        ImGui::SetCursorPos(ImVec2(x, top));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, colour);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 1.2f, em * 1.2f));
        ImGui::BeginChild(id, ImVec2(width, h), ImGuiChildFlags_AlwaysUseWindowPadding);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        body();
        ImGui::EndChild();
    };
    column("##list", 0.0f, left_w, theme::kPanel, [&] {
        draw_roster(b, side);
        ImGui::Dummy(ImVec2(0.0f, em * 0.5f));
        draw_units(b, side);
        draw_verdict(b, side);
    });
    column("##unit", left_w, w - left_w - right_w, theme::kBg, [&] { draw_editor(b, side, out); });
    column("##add", w - right_w, right_w, theme::kPanel, [&] { draw_add(b, side); });
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(0.0f, top), ImVec2(w, top), theme::ink(theme::kLine));
    for (const float x : {left_w, w - right_w}) dl->AddLine(ImVec2(x, top), ImVec2(x, top + h), theme::ink(theme::kLine));
    if (!line.empty()) {
        const bool bad = !status.empty() || message_bad_;
        const ImVec2 p(0.0f, top + h);
        dl->AddRectFilled(p, ImVec2(w, p.y + foot), theme::ink(theme::kRaised));
        dl->AddRectFilled(p, ImVec2(em * 0.25f, p.y + foot), theme::ink(bad ? theme::kBad : theme::kGood));
        ImGui::SetCursorPos(ImVec2(em * 1.2f, p.y + (foot - em) * 0.5f));
        ImGui::TextColored(bad ? theme::kBad : theme::kText, "%s", app::fit_one_line(line, w - em * 2.4f).c_str());
        theme::item_tooltip("%s", line.c_str());
    }
    ImGui::End();
    if (edit_) {
        const std::function<void()> edit = std::move(edit_);
        edit_ = nullptr;
        edit();
    }
    return out;
}

// ---- The top bar ----

void ArmyBuilderScreen::draw_top(ArmyBuilder& b, float height, BuilderRequest& out) {
    const float em = ImGui::GetFontSize();
    const Side side = b.selected_side();
    const float w = ImGui::GetWindowWidth();
    const float pad = em * 1.2f;
    const float bh = em * 2.4f;
    const float by = (height - bh) * 0.5f;

    // From the right: the main action, Save, Import, Lists.
    const float use_w = em * 11.0f;
    float x = w - pad - use_w;
    ImGui::SetCursorPos(ImVec2(x, by));
    if (theme::main_button("Use this list", "Enter", ImVec2(use_w, bh))) out.kind = BuilderRequest::Kind::Done;
    theme::item_tooltip("Back to the New battle page with both lists as they are now (Escape too). Save also keeps this "
                        "one in a file.");
    const auto quiet = [&](const char* label, float width) {
        x -= width + em * 0.6f;
        ImGui::SetCursorPos(ImVec2(x, by));
        return theme::quiet_button(label, ImVec2(width, bh));
    };
    if (quiet("Save", em * 4.6f)) {
        if (b.save_user_replaces(side)) {
            ImGui::OpenPopup("Replace the saved list?");  // D-183: another list of the same name
        } else {
            later([this, &b, side] { save(b, side); });
        }
    }
    theme::item_tooltip("Save this list to %s (named after the army; the stock lists are never overwritten).",
                        b.user_army_path(side).generic_string().c_str());
    draw_save_question(b, side);
    if (quiet("Import...", em * 6.2f)) ImGui::OpenPopup("import");
    menu_at_[1] = {ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y};
    theme::item_tooltip("Import a roster exported by New Recruit or BattleScribe (.rosz, .ros, or New Recruit's JSON): the "
                        "files in rosters/ under the data folder, or a path. Units, loadouts, detachments, the "
                        "disposition, the Warlord and enhancements are matched by their BSData ids; attachments, "
                        "reserves and transports are set here afterwards.");
    draw_import_menu(b, side);
    if (quiet("Lists...", em * 5.4f)) ImGui::OpenPopup("lists");
    menu_at_[0] = {ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y};
    theme::item_tooltip("Load a %s list: the stock lists in data/armies and yours in armies/. Or start again.",
                        b.faction(side).name.c_str());
    draw_lists_menu(b, side);

    // From the left: the way back (D-190 part 40, Joe's playtest: only "Use this list" went back), which side's list, and
    // whose army it is.
    ImGui::SetCursorPos(ImVec2(pad, by));
    if (theme::quiet_button(std::string("\u2190 Main menu"), "Esc", ImVec2(em * 10.0f, bh))) out.kind = BuilderRequest::Kind::Done;
    theme::item_tooltip("Back to the start screen. Both lists stay as they are now; Save keeps this one in a file.");
    ImGui::SameLine(0.0f, em * 1.2f);
    const float sy = (height - em * 2.1f) * 0.5f;
    float sx = ImGui::GetCursorPosX();
    for (const Side s : {Side::A, Side::B}) {
        ImGui::PushID(static_cast<int>(core::side_index(s)));
        ImGui::SetCursorPos(ImVec2(sx, sy));
        sx += theme::segment_width(side_name(s));
        if (theme::segment(side_name(s), s == side, true)) later([&b, s] { b.select(s, std::nullopt); });
        const bool wrong = !views_->problems[core::side_index(s)].empty();
        theme::item_tooltip("%s: %s, %d pts.%s", side_name(s), b.faction(s).name.c_str(), b.points(s),
                            wrong ? " Something in it needs fixing." : "");
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (s == side) {
            dl->AddRectFilled(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y - em * 0.18f),
                              ImGui::GetItemRectMax(), theme::ink(side_ink(s)));
        }
        if (wrong) {
            dl->AddCircleFilled(ImVec2(ImGui::GetItemRectMax().x - em * 0.45f, ImGui::GetItemRectMin().y + em * 0.45f),
                                em * 0.18f, theme::ink(theme::kBad));
        }
        ImGui::PopID();
    }
    const theme::FontScope font(theme::fonts().heading, 1.1f);
    constexpr const char* kTitle = "ARMY BUILDER";
    if (sx + em * 1.4f + ImGui::CalcTextSize(kTitle).x > x - em * 0.6f) return;  // no room beside the buttons
    ImGui::SetCursorPos(ImVec2(sx + em * 1.4f, (height - ImGui::GetFontSize()) * 0.5f));
    ImGui::TextUnformatted(kTitle);
    ImGui::SameLine(0.0f, em * 0.8f);
    ImGui::SetCursorPosY((height - ImGui::GetFontSize()) * 0.5f);
    if (x - ImGui::GetCursorPosX() < em * 5.0f) return;
    const std::string where = "\u203a " + theme::upper(b.faction(side).name) + " \u00b7 " +
                              theme::upper(std::string(core::battle_size_name(b.battle_size())));
    ImGui::TextColored(theme::kTextDim, "%s", app::fit_one_line(where, x - ImGui::GetCursorPosX() - em).c_str());
}

void ArmyBuilderScreen::save(ArmyBuilder& b, Side side) {
    const auto refused = b.save_user(side);
    say(refused ? problem_line(*refused)
                : std::string("Saved ") + side_name(side) + "'s list to " + b.user_army_path(side).generic_string() + ".",
        refused.has_value());
}

void ArmyBuilderScreen::draw_save_question(ArmyBuilder& b, Side side) {
    if (!ImGui::BeginPopupModal("Replace the saved list?", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const float em = ImGui::GetFontSize();
    ImGui::Text("Another list named \"%s\" is already saved (%s).", b.list(side).name.c_str(),
                b.user_army_path(side).filename().string().c_str());
    ImGui::TextUnformatted("Replace it? To keep both, cancel and rename this army.");
    ImGui::Dummy(ImVec2(0.0f, em * 0.4f));
    if (theme::main_button("Replace", nullptr, ImVec2(em * 7.0f, em * 2.3f))) {
        later([this, &b, side] { save(b, side); });
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (theme::quiet_button("Cancel", ImVec2(em * 6.0f, em * 2.3f))) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void ArmyBuilderScreen::draw_lists_menu(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    if (!ImGui::IsPopupOpen("lists")) return;
    const std::vector<ArmyFile> files = b.army_files(side);
    float wide = em * 24.0f;  // a name and its note never overlap
    for (const ArmyFile& f : files) {
        wide = std::max(wide, ImGui::CalcTextSize(((f.stock ? "Stock: " : "") + f.name + b.file_note(f)).c_str()).x + em * 5.0f);
    }
    ImGui::SetNextWindowSizeConstraints(ImVec2(wide, 0.0f), ImVec2(wide, em * 34.0f));
    ImGui::SetNextWindowPos(ImVec2(menu_at_[0].first, menu_at_[0].second + em * 0.3f), ImGuiCond_Appearing, ImVec2(1.0f, 0.0f));
    if (!ImGui::BeginPopup("lists")) return;
    theme::section("LOAD");
    for (const ArmyFile& f : files) {
        ImGui::PushID(f.path.c_str());
        // Its size and points beside the name (its file on hover): a faction's stock lists for the two sizes share one.
        const ImVec2 at(ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x, ImGui::GetCursorScreenPos().y);
        if (ImGui::Selectable(((f.stock ? "Stock: " : "") + f.name).c_str(), b.source(side) == f.path)) {
            later([this, &b, side, path = f.path] {
                const auto refused = b.load(side, path);
                say(refused ? problem_line(*refused) : "Loaded " + b.list(side).name + " for " + side_name(side) + ".",
                    refused.has_value());
            });
        }
        theme::item_tooltip("%s", f.path.c_str());
        theme::text_right(b.file_note(f), at.x, at.y, theme::kTextDim);  // over the row's highlight
        ImGui::PopID();
    }
    if (files.empty()) ImGui::TextColored(theme::kTextDim, "No saved %s list", b.faction(side).name.c_str());
    ImGui::Separator();
    const bool has_stock = !b.faction(side).default_army.empty();  // M140 (D-142): a catalogue faction has none
    if (ImGui::Selectable(has_stock ? "Reset to the stock list" : "New list")) {
        later([this, &b, side] {
            b.reset_to_stock(side);
            say({}, false);
        });
    }
    theme::item_tooltip("%s", has_stock ? "Go back to the faction's stock list: what you changed here is lost unless saved."
                                        : "Start again from an empty roster: what you changed here is lost unless saved.");
    ImGui::EndPopup();
}

// M141 (D-143): the imported list replaces the side's (its faction and the battle size the export's).
void ArmyBuilderScreen::import(ArmyBuilder& b, Side side, const std::string& path) {
    if (const auto refused = b.import_roster(side, path)) {
        say(problem_line(*refused), true);
        return;
    }
    const std::optional<ImportReport>& r = b.import_report(side);
    const std::size_t missed = r ? r->unmatched.size() : 0;
    say("Imported " + path + " for " + side_name(side) +
            (missed == 0 ? std::string(": every entry matched.")
                         : ": " + std::to_string(missed) + (missed == 1 ? " entry" : " entries") +
                               " not imported (hover the import line on the left)."),
        missed != 0);
}

void ArmyBuilderScreen::draw_import_menu(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    ImGui::SetNextWindowPos(ImVec2(menu_at_[1].first, menu_at_[1].second + em * 0.3f), ImGuiCond_Appearing, ImVec2(1.0f, 0.0f));
    if (!ImGui::BeginPopup("import")) return;
    theme::section("EXPORTED ROSTERS");
    const std::vector<std::string> files = b.roster_files();
    for (const std::string& f : files) {
        if (ImGui::Selectable(file_name(f).c_str())) later([this, &b, side, f] { import(b, side, f); });
        theme::item_tooltip("%s", f.c_str());
    }
    if (files.empty()) {
        ImGui::TextColored(theme::kTextDim, "None in %s", (b.data_root() / "rosters").generic_string().c_str());
    }
    ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
    ImGui::SetNextItemWidth(em * 22.0f);
    ImGui::InputTextWithHint("##import_path", "Path to a .rosz, .ros or .json", import_path_.data(), import_path_.size());
    ImGui::SameLine();
    if (ImGui::Button("Import") && import_path_[0] != '\0') {
        later([this, &b, side, path = std::string(import_path_.data())] { import(b, side, path); });
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// ---- The left column: the roster, its units, whether it is legal ----

void ArmyBuilderScreen::draw_roster(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    const RosterView& r = views_->roster;
    const float x = ImGui::GetCursorPosX();
    const float w = ImGui::GetContentRegionAvail().x;
    const float label_w = em * 6.4f;
    const float value_w = w - label_w;
    theme::section("ROSTER");
    if (b.edited(side) || !b.source(side).empty()) {
        // The file the list came from, and whether it has changed since.
        ImGui::SameLine();
        const std::string file = b.source(side).empty() ? std::string() : file_name(b.source(side));
        const std::string text = app::fit_one_line(
            file + (b.edited(side) ? std::string(file.empty() ? "" : " \u00b7 ") + "not saved" : std::string()), w - em * 5.0f);
        ImGui::SetCursorPosX(x + w - ImGui::CalcTextSize(text.c_str()).x);
        ImGui::TextColored(theme::kTextDim, "%s", text.c_str());
        if (!file.empty()) theme::item_tooltip("Loaded from or saved to %s", b.source(side).c_str());
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, em * 0.1f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(em * 0.3f, em * 0.25f));
    const auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(theme::kTextDim, "%s", text);
        ImGui::SameLine();
        ImGui::SetCursorPosX(x + label_w);
    };
    // The army's name (saved lists are named after it).
    label("Name");
    if (!name_active_) std::snprintf(name_.data(), name_.size(), "%s", b.list(side).name.c_str());
    ImGui::SetNextItemWidth(value_w);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, name_active_ ? 1.0f : 0.0f);
    ImGui::PushID(static_cast<int>(core::side_index(side)));
    if (ImGui::InputText("##name", name_.data(), name_.size())) note(b.rename(side, name_.data()));
    ImGui::PopID();
    name_active_ = ImGui::IsItemActive();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    theme::item_tooltip("The army's name: click to change it. Saved lists are named after it.");

    label("Faction");
    if (begin_value("##faction", b.faction(side).name, value_w, theme::kText)) {
        draw_faction_choices(b, side);
        ImGui::EndCombo();
    } else {
        theme::item_tooltip("%s. The two sides play two different factions.", b.faction(side).name.c_str());
    }
    label("Battle size");  // 25.03
    const std::string size = std::string(core::battle_size_name(b.battle_size()));
    if (begin_value("##size", size, value_w, theme::kText)) {
        for (const core::BattleSize s : {core::BattleSize::Incursion, core::BattleSize::StrikeForce}) {
            const std::string text = std::string(core::battle_size_name(s)) + " \u00b7 " +
                                     std::to_string(core::battle_size_points(s)) + " points";
            if (ImGui::Selectable(text.c_str(), s == b.battle_size())) later([&b, s] { b.set_battle_size(s); });
        }
        ImGui::EndCombo();
    } else {
        theme::item_tooltip("Both armies are built for one battle size: its points total and its unit limit (2 at "
                            "Incursion, 3 at Strike Force; double for BATTLELINE and DEDICATED TRANSPORT, 1 for an EPIC "
                            "HERO), Detachment Points (2, 3) and enhancements (2, 4). A side still on its stock list takes "
                            "the stock list for the size.");
    }
    if (!r.format2) {
        label("Detachment");
        ImGui::AlignTextToFramePadding();
        if (theme::link("##muster", "Muster as a roster", theme::kAmber)) {
            later([this, &b, side] { note(b.start_roster(side)); });
        }
        theme::item_tooltip("This list has no detachments, Warlord or enhancements. Make it an army roster, checked against "
                            "the faction's catalogue; an unedited stock list takes its stock roster.");
    } else {
        if (r.army_factions.size() > 1) {  // 25.02
            label("Keyword");
            if (begin_value("##army_faction", r.army_faction.empty() ? "none" : r.army_faction, value_w, theme::kText)) {
                for (const std::string& k : r.army_factions) {
                    if (!ImGui::Selectable(k.c_str(), k == r.army_faction)) continue;
                    later([this, &b, side, k] {
                        note(b.set_army_faction(side, k));
                        if (message_.empty()) say(b.take_notice(), false);  // a disposition changed with it
                    });
                }
                ImGui::EndCombo();
            } else {
                theme::item_tooltip("The faction keyword noted as the army faction.");
            }
        }
        label("Detachment");
        draw_detachment_choices(b, side);
        label("Disposition");  // the Companion's step 1
        const std::string disposition = r.disposition ? std::string(core::force_disposition_title(*r.disposition)) : "none";
        if (begin_value("##roster_disposition", disposition, value_w, r.disposition ? theme::kText : theme::kBad)) {
            if (ImGui::Selectable("None", !r.disposition)) {
                later([this, &b, side] { note(b.set_roster_disposition(side, std::nullopt)); });
            }
            for (const core::ForceDisposition d : core::kForceDispositions) {
                const bool given = std::find(r.dispositions_given.begin(), r.dispositions_given.end(), d) !=
                                   r.dispositions_given.end();
                ImGui::BeginDisabled(!given);
                if (ImGui::Selectable(std::string(core::force_disposition_title(d)).c_str(), r.disposition == d)) {
                    later([this, &b, side, d] { note(b.set_roster_disposition(side, d)); });
                }
                ImGui::EndDisabled();
                if (!given && r.muster_rule.empty()) {
                    theme::item_tooltip("None of the chosen detachments gives it (the Companion's step 1).");
                } else if (!given) {
                    theme::item_tooltip("%s gives the army its force disposition.", r.muster_rule.c_str());
                }
            }
            ImGui::EndCombo();
        } else {
            theme::item_tooltip("The force disposition the roster records (the Tournament Companion's step 1): one the "
                                "detachments give. On the mission pack it is this side's.");
        }
        label("Warlord");  // 25.04
        if (begin_value("##warlord", r.warlord.empty() ? "none" : r.warlord, value_w,
                        r.warlord.empty() ? theme::kBad : theme::kText)) {
            for (const WarlordOptionView& o : b.warlord_options(side)) {
                ImGui::PushID(o.label.c_str());
                ImGui::BeginDisabled(o.refusal.has_value());
                if (ImGui::Selectable(o.label.c_str(), o.chosen)) {
                    later([this, &b, side, unit = o.unit, model = o.model] { note(b.set_warlord(side, unit, model)); });
                }
                ImGui::EndDisabled();
                refusal_tooltip(o.refusal);
                ImGui::PopID();
            }
            ImGui::EndCombo();
        } else {
            theme::item_tooltip("%s%sOne CHARACTER model of a CHARACTER unit with the army faction keyword is your Warlord "
                                "(the WARLORD keyword in the game). Under Towering Example any ADEPTUS TITANICUS model.",
                                r.warlord.c_str(), r.warlord.empty() ? "" : ". ");
        }
        label("Enhancements");
        ImGui::SetCursorPosX(x + label_w + em * 0.3f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(r.enhancements > r.enhancement_limit ? theme::kBad : theme::kText, "%d of %d", r.enhancements,
                           r.enhancement_limit);
        theme::item_tooltip("Given in the unit's column: only CHARACTER units (Upgrades: any unit), no EPIC HERO, one per "
                            "unit, each once (an Upgrade up to three times; the second and third don't count).");
    }
    ImGui::PopStyleVar(2);

    // The points against the battle size's (25.03).
    ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
    const theme::FontScope font(theme::fonts().mono);
    const int points = b.points(side);
    const int limit = core::battle_size_points(b.battle_size());
    const bool over = points > limit;
    const std::string text = std::to_string(points) + " / " + std::to_string(limit);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float bar = w - ImGui::CalcTextSize(text.c_str()).x - em * 0.8f;
    const float share = std::min(1.0f, static_cast<float>(points) / static_cast<float>(std::max(1, limit)));
    const float y = at.y + em * 0.5f;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(at.x, y - em * 0.18f), ImVec2(at.x + bar, y + em * 0.18f), theme::ink(theme::kLine));
    dl->AddRectFilled(ImVec2(at.x, y - em * 0.18f), ImVec2(at.x + bar * share, y + em * 0.18f),
                      theme::ink(over ? theme::kBad : side_ink(side)));
    theme::text_right(text, at.x + w, at.y, over ? theme::kBad : theme::kTextDim);
    ImGui::Dummy(ImVec2(w, em));
    if (over) theme::item_tooltip("%d points over the %s limit.", points - limit, size.c_str());
}

void ArmyBuilderScreen::draw_faction_choices(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    std::string alliance = "-";
    for (const FactionChoice& f : b.faction_choices()) {
        if (f.alliance != alliance) {
            alliance = f.alliance;
            ImGui::SeparatorText(alliance.empty() ? "Other" : alliance.c_str());
        }
        if (f.chapter) ImGui::Indent(em * 1.2f);
        const bool other = b.list(core::opponent(side)).faction == f.id;
        if (ImGui::Selectable(f.name.c_str(), f.id == b.list(side).faction)) {
            later([this, &b, side, id = f.id] { note(b.set_faction(side, id)); });
        }
        if (begin_text_tooltip()) {
            ImGui::TextWrapped("%d datasheets, %d detachments%s.", f.datasheets, f.detachments,
                               f.stock ? "; stock lists" : "; starts on an empty roster");
            if (other) {
                ImGui::TextWrapped("%s plays %s: picking it swaps the two armies (a custom battle needs two different "
                                   "factions).",
                                   side_name(core::opponent(side)), f.name.c_str());
            }
            end_text_tooltip();
        }
        if (f.chapter) ImGui::Unindent(em * 1.2f);
    }
}

void ArmyBuilderScreen::draw_detachment_choices(ArmyBuilder& b, Side side) {
    const RosterView& r = views_->roster;
    const float em = ImGui::GetFontSize();
    std::string chosen;
    for (const DetachmentView& d : r.detachments) {
        if (d.chosen) chosen += (chosen.empty() ? "" : ", ") + d.name;
    }
    const bool none = chosen.empty();
    if (none) chosen = r.muster_rule.empty() ? "none" : "none: " + r.muster_rule;  // D-146
    // 25.03: a 3DP detachment is an Incursion army's only one.
    const std::string dp = r.dp > r.dp_limit && !r.dp_over
                               ? std::to_string(r.dp) + " DP alone"
                               : std::to_string(r.dp) + "/" + std::to_string(r.dp_limit) + " DP";
    const float dp_w = ImGui::CalcTextSize(dp.c_str()).x + em * 0.5f;
    if (open_detachments_ == side) {
        open_combo("##detachments");  // --open-detachments
        open_detachments_.reset();
    }
    // In a narrow column a long name takes the whole row and the DP goes under it: neither is cut off.
    const float row_w = ImGui::GetContentRegionAvail().x;
    const float row_x = ImGui::GetCursorPosX();
    const bool beside = ImGui::CalcTextSize(chosen.c_str()).x + em * 1.6f + dp_w <= row_w;
    const float value_w = beside ? row_w - dp_w : row_w;
    if (begin_value("##detachments", chosen, value_w, none && r.muster_rule.empty() ? theme::kBad : theme::kText)) {
        for (const DetachmentView& d : r.detachments) {
            bool on = d.chosen;
            std::string dispositions;
            for (const core::ForceDisposition f : d.dispositions) {
                dispositions += (dispositions.empty() ? "" : ", ") + std::string(core::force_disposition_title(f));
            }
            const std::string text = d.name + "  (" + std::to_string(d.dp) + " DP" + (d.three_dp && d.dp != 3 ? ", 3DP" : "") + ")";
            if (ImGui::Checkbox(text.c_str(), &on)) {
                later([this, &b, side, name = d.name, on] {
                    note(b.set_detachment(side, name, on));
                    if (message_.empty()) say(b.take_notice(), false);  // a disposition changed with it
                });
            }
            if (!begin_text_tooltip()) continue;
            ImGui::TextWrapped("%s: %d DP. Force dispositions: %s. %d enhancements.", d.name.c_str(), d.dp,
                               dispositions.empty() ? "none" : dispositions.c_str(), d.enhancements);
            // Each rule and stratagem with whether a battle with army rules on applies it (the rules inventory).
            const auto statuses = [](const char* title, const std::vector<RuleStatusView>& items) {
                std::string applied;
                std::string waiting;
                for (const RuleStatusView& v : items) {
                    std::string& to = v.applied ? applied : waiting;
                    to += (to.empty() ? "" : ", ") + v.name;
                }
                if (!applied.empty()) ImGui::TextWrapped("%s played: %s", title, applied.c_str());
                ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
                if (!waiting.empty()) ImGui::TextWrapped("%s not played yet: %s", title, waiting.c_str());
                ImGui::PopStyleColor();
            };
            statuses("Rules", d.rules);
            statuses("Stratagems", d.stratagems);
            if (!b.army_rules()) ImGui::TextWrapped("Army rules are off for this battle, so none of these is played.");
            if (d.three_dp) ImGui::TextWrapped("A 3DP detachment can be an Incursion army's only detachment.");
            end_text_tooltip();
        }
        ImGui::EndCombo();
    } else {
        theme::item_tooltip("%sFrom the faction's detachments, within the battle size's Detachment Points (2 at Incursion, "
                            "3 at Strike Force; a 3DP detachment alone at Incursion).",
                            chosen.empty() ? "" : (chosen + ". ").c_str());
    }
    if (beside) {
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + em * 0.5f);
    } else {
        ImGui::SetCursorPosX(row_x + ImGui::GetStyle().FramePadding.x);
    }
    ImGui::TextColored(r.dp_over ? theme::kBad : theme::kTextDim, "%s", dp.c_str());
}

void ArmyBuilderScreen::draw_units(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    theme::section("UNITS");
    const std::vector<UnitRow>& rows = views_->rows;
    const float w = ImGui::GetContentRegionAvail().x;
    if (rows.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(theme::kTextDim, "No units yet: add some from the right.");
        ImGui::PopTextWrapPos();
        return;
    }
    // The rows take what the box under them leaves, and no more than they need.
    const std::vector<BuilderProblem>& problems = views_->problems[core::side_index(side)];
    float box = wrapped_height(views_->verdict.text, w - em * 1.8f) + em * 1.6f;
    // As draw_verdict writes them, with their unit's name: a shorter line would leave the box too little room.
    for (const BuilderProblem& p : problems) box += wrapped_height(problem_line(b, side, p), w - em * 1.8f) + em * 0.6f;
    if (b.import_report(side)) box += em * 2.6f;
    box = std::min(box, em * 13.0f) + em * 0.8f;
    const float row_h = std::round(em * 2.5f);
    const float needed = row_h * static_cast<float>(rows.size());
    const float room = std::max(row_h * 3.0f, ImGui::GetContentRegionAvail().y - box - ImGui::GetStyle().ItemSpacing.y);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##units", ImVec2(w, std::min(needed, room)));
    const float inner = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const UnitRow& r = rows[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const bool selected = views_->unit == i;
        if (ImGui::InvisibleButton("##unit", ImVec2(inner, row_h))) later([&b, side, i] { b.select(side, i); });
        const bool over = ImGui::IsItemHovered();
        if (selected && (ImGui::IsKeyPressed(ImGuiKey_DownArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow))) {
            ImGui::SetScrollHereY();
        }
        if (begin_text_tooltip()) {
            ImGui::TextWrapped("%s%s", r.name.c_str(), r.warlord ? " (Warlord)" : "");
            if (!r.notes.empty()) ImGui::TextWrapped("%s", r.notes.c_str());
            for (const std::string& p : r.problems) {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::kBad);
                ImGui::TextWrapped("%s", p.c_str());
                ImGui::PopStyleColor();
            }
            end_text_tooltip();
        }
        if (selected || over) dl->AddRectFilled(at, ImVec2(at.x + inner, at.y + row_h), theme::ink(theme::kRaised));
        if (selected) dl->AddRectFilled(at, ImVec2(at.x + em * 0.22f, at.y + row_h), theme::ink(theme::kAmber));
        const float y = at.y + (row_h - em) * 0.5f;
        const std::string points = std::to_string(r.points);
        float right = at.x + inner - em * 0.5f;
        {
            const theme::FontScope font(theme::fonts().mono, 0.95f);
            theme::text_right(points, right, y, theme::kTextDim);
            right -= ImGui::CalcTextSize(points.c_str()).x + em * 0.6f;
        }
        float x = at.x + em * 0.8f;
        const std::string name = app::fit_one_line(r.name, right - x);
        dl->AddText(ImVec2(x, y), theme::ink(r.problems.empty() ? theme::kText : theme::kBad), name.c_str());
        x += ImGui::CalcTextSize(name.c_str()).x + em * 0.5f;
        if (r.warlord && x + em * 5.4f < right) {
            // A star, drawn: the fonts have none.
            const ImVec2 c(x + em * 0.4f, y + em * 0.52f);
            ImVec2 pts[10];
            for (int k = 0; k < 10; ++k) {
                const core::Position p = core::point_around({c.x, c.y}, em * (k % 2 == 0 ? 0.42f : 0.18f),
                                                            36.0f * static_cast<float>(k) - 90.0f);
                pts[k] = ImVec2(p.x, p.y);
            }
            dl->AddConcavePolyFilled(pts, 10, theme::ink(theme::kBone));
            dl->AddText(ImVec2(x + em * 1.0f, y), theme::ink(theme::kBone), "Warlord");
            x += em * 1.5f + ImGui::CalcTextSize("Warlord").x;
        }
        if (!r.notes.empty() && right - x > em * 3.0f) {
            dl->AddText(ImVec2(x, y), theme::ink(theme::kTextDim), app::fit_one_line(r.notes, right - x).c_str());
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

void ArmyBuilderScreen::draw_verdict(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    const Views& v = *views_;
    if (v.rows.empty() && v.problems[core::side_index(side)].empty()) return;
    ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
    const ImVec4& colour = v.verdict.tone == ListVerdict::Tone::Good  ? theme::kGood
                           : v.verdict.tone == ListVerdict::Tone::Note ? theme::kAmber
                                                                      : theme::kBad;
    const float w = ImGui::GetContentRegionAvail().x;
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(colour.x, colour.y, colour.z, 0.09f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em * 0.9f, em * 0.6f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.0f), ImVec2(w, std::max(em * 4.0f, ImGui::GetContentRegionAvail().y)));
    ImGui::BeginChild("##verdict", ImVec2(w, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const ImVec2 p = ImGui::GetWindowPos();
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + em * 0.22f, p.y + ImGui::GetWindowHeight()), theme::ink(colour));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(v.verdict.text.c_str());
    const CoverageView& c = v.coverage;
    if (begin_text_tooltip(36.0f)) {
        // What the engine doesn't play yet of this list (the rules without a record, D-148).
        ImGui::TextWrapped("%s", c.line.c_str());
        ImGui::TextWrapped("%d rules played with army rules on.", c.applied);
        if (c.army_rules_off) ImGui::TextWrapped("The Army rules switch (New battle page) is off, so none is played.");
        const auto part = [](const char* title, const std::vector<std::string>& items) {
            if (items.empty()) return;
            ImGui::SeparatorText(title);
            std::string all;
            for (const std::string& item : items) all += (all.empty() ? "" : ", ") + item;
            ImGui::TextWrapped("%s", all.c_str());
        };
        part("Weapons that can't be taken yet", c.refused_weapons);
        part("Army rules not played", c.army_rules);
        part("Abilities not played", c.abilities);
        part("Detachment rules not played", c.detachment_rules);
        part("Enhancements not played (their points count)", c.enhancements);
        part("Stratagems not played", c.stratagems);
        if (!v.unverified.empty()) {  // M144 (D-146): 25.04's restrictions that can't be checked: a note
            ImGui::SeparatorText("Limits that couldn't be checked");
            for (const BuilderProblem& u : v.unverified) {
                ImGui::TextWrapped("%s", ((u.unit ? b.unit_label(side, *u.unit) + ": " : std::string()) +
                                          problem_line(u.text)).c_str());
            }
        }
        end_text_tooltip();
    }
    for (const BuilderProblem& problem : v.problems[core::side_index(side)]) {
        ImGui::TextColored(theme::kBad, "%s", problem_line(b, side, problem).c_str());
        theme::item_tooltip("%s", plain_first(problem.text).c_str());  // with its rule's number
        if (problem.unit && ImGui::IsItemClicked()) later([&b, side, at = problem.unit] { b.select(side, at); });
    }
    // M141 (D-143): what the last import couldn't place, and the export's points against the list's.
    if (const std::optional<ImportReport>& r = b.import_report(side)) {
        const bool differ = r->export_points && *r->export_points != b.points(side);
        std::string line = "Imported " + file_name(r->file) + ": ";
        line += r->unmatched.empty() ? "every entry matched"
                                     : std::to_string(r->unmatched.size()) +
                                           (r->unmatched.size() == 1 ? " entry" : " entries") + " not imported";
        if (differ) line += ", points differ";
        ImGui::TextColored(r->unmatched.empty() && !differ ? theme::kTextDim : theme::kBad, "%s.", line.c_str());
        if (begin_text_tooltip(40.0f)) {
            ImGui::TextWrapped("%s (%s), matched by BSData ids.", r->file.c_str(),
                               std::string(core::roster_format_name(r->format)).c_str());
            if (differ) ImGui::TextWrapped("The export counts %d pts, the engine %d.", *r->export_points, b.points(side));
            if (!r->unmatched.empty()) ImGui::SeparatorText("Not imported");
            for (const core::RosterUnmatched& u : r->unmatched) {
                ImGui::TextWrapped("%s: %s", u.entry.c_str(), problem_line(u.reason).c_str());
            }
            end_text_tooltip();
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::EndChild();
}

// ---- The middle column: the selected unit ----

void ArmyBuilderScreen::draw_editor(ArmyBuilder& b, Side side, BuilderRequest& out) {
    const float em = ImGui::GetFontSize();
    if (!views_->unit || *views_->unit >= b.list(side).units.size()) {
        theme::section("UNIT");
        ImGui::TextColored(theme::kTextDim, "Add a unit from the right to choose its models and weapons.");
        return;
    }
    const std::size_t unit = *views_->unit;
    ImGui::PushID(static_cast<int>(unit));
    const std::optional<core::Datasheet> sheet = b.datasheet(side, unit);
    const float x = ImGui::GetCursorPosX();
    const float w = ImGui::GetContentRegionAvail().x;
    theme::section("UNIT");
    // Its datasheet, a copy and its removal, at the right.
    const float gap = em * 1.2f;
    float links = gap * 2.0f;
    for (const char* t : {"Datasheet", "Copy", "Remove"}) links += ImGui::CalcTextSize(t).x;
    ImGui::SameLine();
    ImGui::SetCursorPosX(x + w - links);
    if (theme::link("##sheet", "Datasheet", theme::kTextDim)) out.datasheet = std::pair{side, unit};
    theme::item_tooltip("The unit's datasheet: profiles, weapons, abilities and keywords.");
    ImGui::SameLine(0.0f, gap);
    if (theme::link("##copy", "Copy", theme::kTextDim)) {
        later([this, &b, side, unit] { note(b.duplicate_unit(side, unit)); });
    }
    theme::item_tooltip("Add a copy of this unit, with the same models and weapons.");
    ImGui::SameLine(0.0f, gap);
    if (theme::link("##remove", "Remove", theme::kBad)) {
        later([this, &b, side, unit] { note(b.remove_unit(side, unit)); });
    }
    theme::item_tooltip("Take this unit out of the list.");

    theme::heading(app::fit_one_line(builder_unit_name(b, side, unit), w * 0.6f).c_str(), 2.1f);
    const int models = b.models(side, unit);
    std::string line = std::to_string(models) + (models == 1 ? " model" : " models") + " \u00b7 " +
                       std::to_string(b.unit_points(side, unit)) + " pts";
    if (sheet) {
        std::string keywords;
        for (const auto* list : {&sheet->keywords, &sheet->faction_keywords}) {
            for (const std::string& k : *list) keywords += (keywords.empty() ? "" : ", ") + k;
        }
        if (!keywords.empty()) line += " \u00b7 " + keywords;
    }
    ImGui::TextColored(theme::kTextDim, "%s", app::fit_one_line(line, w).c_str());
    const std::string ally = b.points_note(side, unit);  // M182a (D-201): D-200's allied price
    theme::item_tooltip("%s%s%s", line.c_str(), ally.empty() ? "" : "\nIt ", ally.c_str());
    ImGui::PushTextWrapPos(0.0f);
    for (const std::string& p : views_->rows[unit].problems) ImGui::TextColored(theme::kBad, "%s", p.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Dummy(ImVec2(0.0f, em * 0.6f));

    draw_models(b, side, unit);
    draw_mark(b, side, unit);
    draw_enhancement(b, side, unit);
    draw_before_battle(b, side, unit);
    draw_rules(b);
    ImGui::PopID();
}

void ArmyBuilderScreen::draw_models(ArmyBuilder& b, Side side, std::size_t unit) {
    const float em = ImGui::GetFontSize();
    theme::section("MODELS AND WEAPONS");
    if (const std::optional<core::Datasheet> sheet = b.datasheet(side, unit); sheet && sheet->min_models != sheet->max_models) {
        ImGui::SameLine();
        ImGui::TextColored(theme::kTextDim, "%d\u2013%d models", sheet->min_models, sheet->max_models);
    }
    const std::vector<GroupView> groups = b.groups(side, unit);
    const std::vector<ModelTypeView> types = b.model_types(side, unit);
    std::string left_out;
    const std::optional<core::Datasheet> limits = b.datasheet(side, unit);
    const bool full = limits && b.models(side, unit) >= limits->max_models;  // 02.06
    for (const ModelTypeView& type : types) {
        const auto of_type = [&](const GroupView& g) { return g.type == type.name; };
        const int type_groups = static_cast<int>(std::count_if(groups.begin(), groups.end(), of_type));
        ImGui::PushID(type.name.c_str());
        if (type.unavailable && type.count == 0) {
            left_out += (left_out.empty() ? "" : "\n") + type.name + ": " + problem_line(*type.unavailable);
        } else if (type.count == 0) {
            // None of this type yet: its name, dim, and a way to add one.
            const float w = ImGui::GetContentRegionAvail().x;
            const float x = ImGui::GetCursorPosX();
            ImGui::Dummy(ImVec2(0.0f, em * 0.15f));
            ImGui::SetCursorPosX(x + em * 2.6f);
            ImGui::TextColored(theme::kTextDim, "%s", app::fit_one_line(type.name, w - em * 8.0f).c_str());
            theme::item_tooltip("%s: %d to %d in the unit.", type.name.c_str(), type.min, type.max);
            ImGui::SameLine();
            ImGui::SetCursorPosX(x + w - ImGui::CalcTextSize("+ Add").x);
            if (theme::link("##add_type", "+ Add", full ? theme::kTextDim : theme::kAmber)) {
                later([this, &b, side, unit, name = type.name] { note(b.add_model_type(side, unit, name)); });
            }
            theme::item_tooltip(full ? "The unit is full: take a model out before adding a %s."
                                     : "Add a %s with its usual weapons.",
                                type.name.c_str());
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x, at.y + em * 0.2f), ImVec2(at.x + w, at.y + em * 0.2f),
                                                theme::ink(theme::kLine));
            ImGui::Dummy(ImVec2(0.0f, em * 0.4f));
        }
        for (std::size_t g = 0; g < groups.size(); ++g) {
            if (of_type(groups[g])) draw_group(b, side, unit, g, groups[g], type, type_groups);
        }
        ImGui::PopID();
    }
    if (!left_out.empty()) {
        ImGui::TextColored(theme::kTextDim, "Some model types can't be played yet.");
        theme::item_tooltip("%s", left_out.c_str());
    }
    ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
}

void ArmyBuilderScreen::draw_group(ArmyBuilder& b, Side side, std::size_t unit, std::size_t group, const GroupView& g,
                                   const ModelTypeView& type, int type_groups) {
    const float em = ImGui::GetFontSize();
    ImGui::PushID(static_cast<int>(group));
    const float x = ImGui::GetCursorPosX();
    const float w = ImGui::GetContentRegionAvail().x;
    const float y0 = ImGui::GetCursorPosY() + em * 0.45f;
    const float frame = ImGui::GetFrameHeight();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // The count stepper (02.06: within the type's range and the unit's maximum).
    float right = x + w;
    if (type.max > 1) {
        const float step_w = em * 1.4f;
        const float count_w = em * 1.9f;
        const float sx = right - step_w * 2.0f - count_w;
        const float sy = y0 + (frame - em * 1.4f) * 0.5f;
        ImGui::SetCursorPos(ImVec2(sx, sy));
        if (step("##less", "\u2013", g.count > 1)) {
            later([this, &b, side, unit, group, n = g.count - 1] { note(b.set_count(side, unit, group, n)); });
        }
        const std::string count = std::to_string(g.count);
        ImGui::SetCursorPos(ImVec2(sx + step_w + (count_w - ImGui::CalcTextSize(count.c_str()).x) * 0.5f, y0 + (frame - em) * 0.5f));
        ImGui::TextUnformatted(count.c_str());
        theme::item_tooltip("%d of %s in the unit; it can have %d to %d.", type.count, type.name.c_str(), type.min, type.max);
        ImGui::SetCursorPos(ImVec2(right - step_w, sy));
        if (step("##more", "+", type.count < type.max)) {
            later([this, &b, side, unit, group, n = g.count + 1] { note(b.set_count(side, unit, group, n)); });
        }
        right = sx - em * 0.8f;
    }

    // The badge and the model type.
    ImGui::SetCursorPos(ImVec2(x, y0));
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float r = em * 0.85f;
    const std::string badge = group_badge(g, type);
    dl->AddCircleFilled(ImVec2(at.x + r, at.y + frame * 0.5f), r, theme::ink(side_ink(side)));
    {
        const theme::FontScope font(theme::fonts().bold, 0.8f);
        const ImVec2 t = ImGui::CalcTextSize(badge.c_str());
        dl->AddText(ImVec2(at.x + r - t.x * 0.5f, at.y + (frame - t.y) * 0.5f), theme::ink(theme::kBg), badge.c_str());
    }
    const float name_x = x + em * 2.6f;
    // The weapons beside the name, or under it in a column too narrow for both.
    const float beside_x = std::max(name_x + em * 9.0f, x + w * 0.4f);
    const bool under = right - beside_x < em * 8.0f;
    const float slots_x = under ? name_x : beside_x;
    const float name_right = under ? right : beside_x;
    const float name_w = name_right - name_x - em * 0.6f;
    ImGui::SetCursorPos(ImVec2(name_x, y0 + (frame - em) * 0.5f));
    ImGui::TextUnformatted(app::fit_one_line(type.name, name_w).c_str());
    theme::item_tooltip("%s: %d in the unit (%d to %d).", type.name.c_str(), type.count, type.min, type.max);
    float name_end = y0 + frame;
    // Another loadout for some of them, and its undoing, only where they apply.
    ImGui::SetCursorPos(ImVec2(name_x, name_end));
    bool any = false;
    const auto small_link = [&](const char* id, const char* text) {
        if (any && ImGui::GetItemRectMax().x + em + ImGui::CalcTextSize(text).x <
                       ImGui::GetWindowPos().x + name_right - em * 0.4f) {
            ImGui::SameLine(0.0f, em * 0.8f);
        } else {
            ImGui::SetCursorPosX(name_x);
        }
        any = true;
        return theme::link(id, text, theme::kTextDim);
    };
    if (type.has_options && g.count > 1) {
        if (small_link("##split", "Split")) later([this, &b, side, unit, group] { note(b.split_group(side, unit, group)); });
        theme::item_tooltip("Give some of these models different weapons: one moves to a row of its own (raise its count "
                            "there).");
    }
    if (type_groups > 1) {
        if (small_link("##merge", "Merge")) later([this, &b, side, unit, group] { note(b.merge_group(side, unit, group)); });
        theme::item_tooltip("These models join the other %s row, and take its weapons.", g.type.c_str());
    }
    if (type.count - g.count >= type.min) {
        if (small_link("##remove", "Remove")) {
            later([this, &b, side, unit, group] { note(b.remove_group(side, unit, group)); });
        }
        theme::item_tooltip("Take these models out of the unit.");
    }
    if (any) name_end = ImGui::GetCursorPosY();

    // The weapons that can be chosen, two to a line; those that can't, in words under them.
    std::vector<std::size_t> open;
    for (std::size_t s = 0; s < g.slots.size(); ++s) {
        if (is_choice(g.slots[s])) open.push_back(s);
    }
    if (under) right = x + w;  // clear of the count too
    const float room = right - slots_x;
    const float gap = em * 0.8f;
    const bool two = room >= em * 17.0f;
    const float combo_w = two ? (room - gap) * 0.5f : room;
    float y = under ? name_end : y0;
    for (std::size_t k = 0; k < open.size(); ++k) {
        const std::size_t s = open[k];
        const SlotView& slot = g.slots[s];
        const bool second = two && k % 2 == 1;
        const bool lone = two && k % 2 == 0 && k + 1 == open.size();  // alone on its line: at the right, as the others end
        ImGui::SetCursorPos(ImVec2(second || lone ? slots_x + combo_w + gap : slots_x, y));
        ImGui::PushID(static_cast<int>(s));
        const std::string whole = slot.chosen ? option_label(slot.options[*slot.chosen]) : std::string("doesn't fit");
        if (open_slot_ && open_slot_->first == group && open_slot_->second == s) {
            open_combo("##slot");  // --open-slot (screenshots)
            open_slot_.reset();
        }
        if (begin_choice("##slot", whole, combo_w)) {
            ImGui::TextColored(theme::kTextDim, "%s", slot.name.c_str());
            for (std::size_t o = 0; o < slot.options.size(); ++o) {
                const OptionView& option = slot.options[o];
                ImGui::PushID(static_cast<int>(o));
                ImGui::BeginDisabled(option.refusal.has_value());
                if (ImGui::Selectable(option_label(option).c_str(), slot.chosen == o)) {
                    later([this, &b, side, unit, group, s, o] { note(b.set_option(side, unit, group, s, o)); });
                }
                ImGui::EndDisabled();
                refusal_tooltip(option.refusal);
                ImGui::PopID();
            }
            ImGui::EndCombo();
        } else {
            theme::item_tooltip("%s: %s", slot.name.c_str(), whole.c_str());
        }
        ImGui::PopID();
        if (!two || second || k + 1 == open.size()) y += frame + em * 0.4f;
    }
    std::string fixed;
    for (const std::string& weapon : fixed_weapons(g)) fixed += (fixed.empty() ? "" : ", ") + weapon;
    if (!fixed.empty()) {
        ImGui::SetCursorPos(ImVec2(slots_x, open.empty() && !under ? y0 + (frame - em) * 0.5f : y));
        ImGui::PushTextWrapPos(right);
        ImGui::TextColored(theme::kTextDim, "%s", fixed.c_str());
        ImGui::PopTextWrapPos();
        theme::item_tooltip("%s", open.empty() ? "What each of these models has: there is nothing to choose."
                                               : "Each of these models has this too.");
        y = ImGui::GetCursorPosY();
    }
    if (!g.fits) {
        ImGui::SetCursorPos(ImVec2(slots_x, y));
        ImGui::TextColored(theme::kBad, "These weapons don't fit the datasheet's options.");
        y = ImGui::GetCursorPosY();
    }
    ImGui::SetCursorPos(ImVec2(x, std::max(name_end, y) + em * 0.15f));
    const ImVec2 end = ImGui::GetCursorScreenPos();
    dl->AddLine(end, ImVec2(end.x + w, end.y), theme::ink(theme::kLine));
    ImGui::Dummy(ImVec2(w, 1.0f));
    ImGui::PopID();
}

// M162 (D-168): the keyword a detachment rule makes the unit gain, noted on the roster.
void ArmyBuilderScreen::draw_mark(ArmyBuilder& b, Side side, std::size_t unit) {
    const std::vector<MarkOptionView> options = b.mark_options(side, unit);
    if (options.empty()) return;  // no detachment's rule gives one, or the unit gains none
    const float em = ImGui::GetFontSize();
    theme::section("MARK OF CHAOS");
    const float edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool first = true;
    for (const MarkOptionView& o : options) {
        const std::string label = o.mark ? title_words(o.label) : std::string("None");
        const bool wrap = !first && ImGui::GetItemRectMax().x + theme::segment_width(label.c_str()) > edge;
        ImGui::BeginDisabled(o.refusal.has_value());
        if (theme::segment(label.c_str(), o.chosen, first || wrap)) {
            later([this, &b, side, unit, mark = o.mark] { note(b.set_mark(side, unit, mark)); });
        }
        ImGui::EndDisabled();
        if (o.chosen) {
            const ImVec2 lo = ImGui::GetItemRectMin();
            const ImVec2 hi = ImGui::GetItemRectMax();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(lo.x, hi.y - em * 0.18f), hi, theme::ink(theme::kAmber));
        }
        if (o.refusal) {
            refusal_tooltip(o.refusal);
        } else {
            theme::item_tooltip("The Marks of Chaos: the keyword this unit gains, noted on the roster.");
        }
        first = false;
    }
    ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
}

void ArmyBuilderScreen::draw_enhancement(ArmyBuilder& b, Side side, std::size_t unit) {
    const float em = ImGui::GetFontSize();
    const std::vector<EnhancementOptionView>& options = views_->enhancements;
    theme::section("ENHANCEMENT");
    if (const std::string why = no_enhancement_reason(b, side, unit, options); !why.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(theme::kTextDim, "%s", why.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
        return;
    }
    std::string preview = "No enhancement";
    std::string text;
    const auto chosen = std::find_if(options.begin(), options.end(), [](const EnhancementOptionView& o) { return o.chosen; });
    if (chosen != options.end()) {
        preview = chosen->label;
        text = chosen->text;
    } else if (const auto& rec = b.list(side).units[unit].enhancement) {
        preview = rec->name + " (not offered)";
    }
    const float width = std::min(ImGui::GetContentRegionAvail().x, em * 26.0f);
    if (begin_choice("##enhancement", preview, width)) {
        for (const EnhancementOptionView& o : options) {
            ImGui::PushID(o.label.c_str());
            ImGui::BeginDisabled(o.refusal.has_value());
            if (ImGui::Selectable(o.label.c_str(), o.chosen)) {
                later([this, &b, side, unit, record = o.record] { note(b.set_enhancement(side, unit, record)); });
            }
            ImGui::EndDisabled();
            if ((o.refusal || !o.text.empty()) && begin_text_tooltip()) {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::kBad);
                if (o.refusal) ImGui::TextWrapped("%s", problem_line(*o.refusal).c_str());
                ImGui::PopStyleColor();
                if (!o.text.empty()) ImGui::TextWrapped("%s", o.text.c_str());
                if (o.record) {
                    ImGui::TextWrapped("%s", o.applied ? "Its points count, and its effect is played with army rules on."
                                                       : "Its points count; its effect is not played yet.");
                }
                end_text_tooltip();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    } else {
        theme::item_tooltip("%s", text.empty() ? "An enhancement of a chosen detachment: its points are added to the unit's."
                                               : text.c_str());
    }
    ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
}

// What is settled as the armies are formed: attached units (19.01), transports (18.01), strategic reserves (20.01), and a
// rule's selections and splits.
void ArmyBuilderScreen::draw_before_battle(ArmyBuilder& b, Side side, std::size_t unit) {
    const float em = ImGui::GetFontSize();
    theme::section("BEFORE THE BATTLE");
    const float x = ImGui::GetCursorPosX();
    const float value_x = x + em * 8.0f;
    const float value_w = std::min(ImGui::GetContentRegionAvail().x - em * 8.0f, em * 18.0f);
    const auto choice = [&](const char* label, const char* id, const std::vector<AttachOptionView>& options, const char* help,
                            auto&& set) {
        if (options.empty()) return;
        std::string preview = options.front().label;
        for (const AttachOptionView& o : options) {
            if (o.chosen) preview = o.label;
        }
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label);
        ImGui::SameLine();
        ImGui::SetCursorPosX(value_x);
        if (begin_choice(id, preview, value_w)) {
            for (const AttachOptionView& o : options) {
                ImGui::PushID(o.label.c_str());
                ImGui::BeginDisabled(o.refusal.has_value());
                if (ImGui::Selectable(o.label.c_str(), o.chosen)) later([this, set, to = o.bodyguard] { note(set(to)); });
                ImGui::EndDisabled();
                refusal_tooltip(o.refusal);
                ImGui::PopID();
            }
            ImGui::EndCombo();
        } else {
            theme::item_tooltip("%s", help);
        }
    };
    choice("Attached to", "##attach", b.attach_options(side, unit),
           b.joins_another(side, unit)
               ? "Before the battle this unit joins one of these units and counts as part of it for the whole battle. "
                 "If it must join one and can't, it takes no part in the battle and counts as destroyed."
               : "Leader / Support: before the battle this unit can lead one of the units its datasheet lists, forming "
                 "one attached unit with it. Each bodyguard unit can have one leader and one support unit (some can have "
                 "two leaders).",
           [&b, side, unit](std::optional<std::size_t> to) { return b.set_attachment(side, unit, to); });
    choice("Embarked in", "##embark", b.embark_options(side, unit),
           "Transports: the unit starts the battle embarked within this TRANSPORT, not on the battlefield; it disembarks in "
           "its Movement phase. Its models must be eligible and fit the transport capacity left.",
           [&b, side, unit](std::optional<std::size_t> to) { return b.set_embarked_in(side, unit, to); });
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
    {
        const bool attached = b.list(side).units[unit].attached_to.has_value();
        bool on = b.in_reserves(side, unit);
        ImGui::BeginDisabled(attached);
        if (theme::toggle("Strategic reserves", attached ? "with the unit it is attached to" : "", on,
                          attached ? "An attached unit goes into strategic reserves with its bodyguard unit: mark the "
                                     "bodyguard."
                                   : "Not set up during deployment; it arrives by an ingress move from battle round 2 (wholly "
                                     "within 6\" of a battlefield edge, more than 8\" from the enemy; Deep Strike anywhere "
                                     "more than 8\" away), or is destroyed at the end of battle round 3. At most 50% of the "
                                     "points limit in reserves.")) {
            later([this, &b, side, unit, on] { note(b.set_reserves(side, unit, on)); });
        }
        ImGui::EndDisabled();
    }
    if (const std::optional<SelectionOptionView> s = b.split_option(side, unit)) {
        // M181b (D-199, LS1): the unit split in two in the Declare Battle Formations step.
        bool on = s->chosen;
        const std::string help = s->refusal ? problem_line(*s->refusal)
                                            : "Split into two units in the Declare Battle Formations step" +
                                                  (s->how.empty() ? "" : ": " + s->how) +
                                                  ", each with its own Starting Strength (its leaders stay with the first).";
        ImGui::BeginDisabled(s->refusal.has_value());
        if (theme::toggle("Split into two units", s->rule.c_str(), on, help.c_str())) {
            later([this, &b, side, unit, on] { note(b.set_split(side, unit, on)); });
        }
        ImGui::EndDisabled();
    }
    for (const SelectionOptionView& o : b.selection_options(side, unit)) {  // M168 (D-174)
        bool on = o.chosen;
        const std::string help =
            o.refusal ? problem_line(*o.refusal) : "A detachment rule's selection when mustering, noted on the roster.";
        ImGui::BeginDisabled(o.refusal.has_value());
        if (theme::toggle(("Selected by " + o.rule).c_str(), "", on, help.c_str())) {
            later([this, &b, side, unit, rule = o.rule, on] { note(b.set_selected(side, unit, rule, on)); });
        }
        ImGui::EndDisabled();
    }
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0.0f, em * 0.8f));
}

void ArmyBuilderScreen::draw_rules(const ArmyBuilder& b) {
    const std::vector<UnitRuleLine>& rules = views_->rules;
    if (rules.empty()) return;
    const float em = ImGui::GetFontSize();
    theme::section("RULES THIS UNIT BRINGS");
    if (!b.army_rules()) {
        ImGui::SameLine();
        ImGui::TextColored(theme::kTextDim, "army rules are off for this battle");
    }
    const float x = ImGui::GetCursorPosX() + em * 0.9f;
    for (std::size_t i = 0; i < rules.size(); ++i) {
        const UnitRuleLine& r = rules[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::SetCursorPosX(x);
        ImGui::BeginGroup();
        {
            const theme::FontScope font(theme::fonts().bold);
            ImGui::TextUnformatted(r.name.c_str());
        }
        ImGui::SameLine(0.0f, em * 0.3f);
        const std::string from = r.from.empty() ? std::string() : "(" + r.from + ") ";
        ImGui::TextColored(theme::kTextDim, "%s\u00b7", from.c_str());
        ImGui::SameLine(0.0f, em * 0.3f);
        ImGui::TextColored(core::is_applied(r.status) ? theme::kGood : theme::kTextDim, "%s",
                           rule_status_words(r.status).c_str());
        ImGui::EndGroup();
        theme::item_tooltip("%s", r.reason.c_str());
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x, at.y - em * 0.1f), ImVec2(at.x + em * 0.18f, at.y + em * 1.25f),
                                                  theme::ink(theme::kLine));
        ImGui::PopID();
    }
}

// ---- The right column: the datasheets to add (M140, D-142) ----

void ArmyBuilderScreen::draw_add(ArmyBuilder& b, Side side) {
    const float em = ImGui::GetFontSize();
    theme::section("ADD A UNIT");
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(em * 0.7f, em * 0.55f));
    ImGui::SetNextItemWidth(-FLT_MIN);
    // A search looks through every type; a chip picked after it narrows what it found.
    if (ImGui::InputTextWithHint("##search", "Search by name or keyword...", search_.data(), search_.size(),
                                 ImGuiInputTextFlags_AutoSelectAll) &&
        search_[0] != '\0') {
        filter_keyword_.clear();
    }
    ImGui::PopStyleVar();
    // The common types as chips, the rest behind "More".
    const float edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool first = true;
    const auto place = [&](const char* text) {
        if (!first && ImGui::GetItemRectMax().x + em * 0.35f + chip_width(text) <= edge) ImGui::SameLine(0.0f, em * 0.35f);
        first = false;
    };
    const auto pick = [&](const std::string& text, const std::string& keyword) {
        place(text.c_str());
        if (chip(text.c_str(), filter_keyword_ == keyword)) filter_keyword_ = keyword;
    };
    static constexpr const char* kCommon[] = {"Character", "Battleline", "Infantry", "Vehicle", "Monster"};
    std::vector<std::string> more;
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(em * 0.35f, em * 0.35f));
    pick("All", "");
    for (const std::string& k : views_->filters) {
        if (std::find(std::begin(kCommon), std::end(kCommon), k) != std::end(kCommon)) {
            pick(filter_chip(k), k);
        } else {
            more.push_back(k);
        }
    }
    if (b.has_roster(side)) {
        pick("Allies", kAlliesFilter);
        theme::item_tooltip("The datasheets without your army faction's keyword.");
    }
    if (!more.empty()) {
        const bool chosen = std::find(more.begin(), more.end(), filter_keyword_) != more.end();
        const std::string text = chosen ? filter_chip(filter_keyword_) : "More...";
        place(text.c_str());
        if (chip(text.c_str(), chosen)) ImGui::OpenPopup("more");
        if (ImGui::BeginPopup("more")) {
            for (const std::string& k : more) {
                if (ImGui::Selectable(filter_chip(k).c_str(), k == filter_keyword_)) filter_keyword_ = k;
            }
            ImGui::EndPopup();
        }
    }
    place("Can add");
    if (chip("Can add", addable_only_)) addable_only_ = !addable_only_;
    theme::item_tooltip("Only the datasheets that can be added now.");
    ImGui::PopStyleVar();
    ImGui::Dummy(ImVec2(0.0f, em * 0.2f));

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##add_list", ImVec2(0.0f, 0.0f));
    const float w = ImGui::GetContentRegionAvail().x - em * 0.3f;
    const float row_h = std::round(em * 2.4f);
    const float add_w = ImGui::CalcTextSize("+ Add").x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (views_->add.empty()) ImGui::TextColored(theme::kTextDim, "No datasheet matches.");
    for (const AddGroup& g : views_->add) {
        ImGui::Dummy(ImVec2(0.0f, em * 0.5f));
        theme::section(g.title.c_str());
        for (const AddRow& r : g.rows) {
            const AddUnitView& v = r.view;
            ImGui::PushID((v.unit_file + v.name).c_str());
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const bool can = !v.refusal;
            ImGui::BeginDisabled(!can);
            if (ImGui::InvisibleButton("##row", ImVec2(w, row_h))) {
                later([this, &b, side, file = v.unit_file] { note(b.add_unit(side, file)); });
            }
            ImGui::EndDisabled();
            const bool over = can && ImGui::IsItemHovered();
            const bool dim = !can || (r.over && !over);  // over the points: dim until the mouse is on it, as it can still be added
            if (begin_text_tooltip()) {
                ImGui::TextWrapped("%s", v.name.c_str());
                if (v.refusal) {
                    ImGui::PushStyleColor(ImGuiCol_Text, theme::kBad);
                    ImGui::TextWrapped("%s", problem_line(*v.refusal).c_str());
                    ImGui::PopStyleColor();
                }
                if (r.over) ImGui::TextWrapped("It takes the list over its points: you can add it and take something else out.");
                if (v.limit > 0) ImGui::TextWrapped("%d of %d in the list.", v.copies, v.limit);
                ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
                if (!v.coverage.empty()) ImGui::TextWrapped("Not played yet: %s.", v.coverage.c_str());
                if (!v.points_note.empty()) ImGui::TextWrapped("Points: it %s.", v.points_note.c_str());  // M182a (D-201)
                std::string keywords;
                for (const std::string& k : v.keywords) keywords += (keywords.empty() ? "" : ", ") + k;
                ImGui::TextWrapped("%s", keywords.c_str());
                ImGui::PopStyleColor();
                end_text_tooltip();
            }
            if (over) dl->AddRectFilled(at, ImVec2(at.x + w, at.y + row_h), theme::ink(theme::kRaised));
            const float y = at.y + (row_h - em) * 0.5f;
            const ImVec4 off(theme::kTextDim.x, theme::kTextDim.y, theme::kTextDim.z, 0.6f);
            float right = at.x + w - em * 0.4f;
            if (can && !r.over) {
                theme::text_right("+ Add", right, y, theme::kAmber);
                right -= add_w + em * 1.4f;
            } else {
                const std::string reason =
                    can ? "over " + std::to_string(core::battle_size_points(b.battle_size())) + " pts" : r.short_reason;
                theme::text_right(reason, right, y, theme::kTextDim);
                right -= ImGui::CalcTextSize(reason.c_str()).x + em * 0.7f;
            }
            {
                const theme::FontScope font(theme::fonts().mono, 0.95f);
                theme::text_right(r.points, right, y, dim ? off : theme::kTextDim);
                right -= ImGui::CalcTextSize(r.points.c_str()).x + em * 0.8f;
            }
            const float x = at.x + em * 0.6f;
            const std::string name = app::fit_one_line(v.name, right - x);
            dl->AddText(ImVec2(x, y), theme::ink(dim ? off : theme::kText), name.c_str());
            if (can && v.copies > 0) {
                const std::string copies = std::to_string(v.copies) + " in the list";
                const float cx = x + ImGui::CalcTextSize(name.c_str()).x + em * 0.7f;
                if (cx + ImGui::CalcTextSize(copies.c_str()).x < right) {
                    dl->AddText(ImVec2(cx, y), theme::ink(off), copies.c_str());
                }
            }
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

}  // namespace wh40k::client
