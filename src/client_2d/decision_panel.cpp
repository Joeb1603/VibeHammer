#include "decision_panel.hpp"

#include "auto_actions.hpp"
#include "choice_groups.hpp"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <functional>
#include <string>
#include <string_view>
#include <variant>

#include "action_text.hpp"
#include "auto_charge_move.hpp"
#include "auto_fight_move.hpp"
#include "board_view.hpp"
#include "theme.hpp"
#include "unit_style.hpp"
#include "casualty_order.hpp"
#include "core/engine/movement.hpp"
#include "core/state/deployment.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "decision_view.hpp"
#include "deploy_card.hpp"
#include "deploy_plan.hpp"
#include "dice_cards.hpp"
#include "move_plan.hpp"
#include "panel_cards.hpp"
#include "rules_help.hpp"
#include "terrain_view.hpp"
#include "warhead_view.hpp"

namespace wh40k::client {

namespace {

namespace theme = app::theme;

// Look A part 7 (D-190): the last headline drawn, for the bar under the board (`DecisionPanel::last_headline`).
std::string g_last_headline;
bool g_quiet_headline = false;  // set_quiet_headline
// Look A (D-190, the layout pass): the amber main action is drawn pinned at the action panel's foot, after the panel's
// content: the decision names it (`g_pin_label`, this frame) and learns of a click on it the next frame
// (`g_pin_clicked`, the label that was clicked, at the step it was clicked: `g_pin_clicked_step`), so a click only ever
// presses the button that carried that label at that step (never a later decision's button with the same label).
std::string g_pin_label;
std::string g_pin_tooltip;
std::string g_pin_clicked;
std::size_t g_pin_step = 0;          // the session's step the panel was drawn for this frame (DecisionPanel::draw)
std::size_t g_pin_clicked_step = 0;  // the step the pinned button was clicked at
bool g_pin_had = false;
bool g_pin_hovered = false;  // the pinned main button was under the mouse when last drawn
bool g_pin_disabled = false;  // the main action can't be taken yet (its tooltip says why)
bool g_pin_quiet = false;    // pinned but not Space's, and not amber
bool g_after_reset = false;  // the last thing done was a Reset (primary_button)
// D-190 part 23: the quiet actions beside it, answered as it is.
struct PinSide {
    std::string label;
    std::string key;
    std::string tooltip;
};
std::vector<PinSide> g_pin_sides;
std::string g_pin_side_clicked;

const ImVec4 kHighlight{1.0f, 0.85f, 0.3f, 1.0f};
const ImVec4 kWarning{1.0f, 0.75f, 0.3f, 1.0f};

std::string unit_name(const core::GameState& gs, core::UnitId id) {
    // D-065: the same numbered name as the board label; D-185: without the id the board never shows (a mirror match's
    // side instead, unit_player_name).
    return unit_player_name(gs, id);
}

std::string shot_text(const core::GameState& gs, const ShotOption& o) {
    return o.profile + " -> " + unit_name(gs, o.declaration.target);
}

std::string declaration_text(const core::GameState& gs, const ShotPlan& plan, const core::ShotDeclaration& d) {
    for (const ShotOption& o : plan.options()) {
        if (o.declaration == d) return shot_text(gs, o);
    }
    return "?";
}

std::string melee_text(const core::GameState& gs, const core::MeleeDeclaration& d, const MeleePlan& plan) {
    std::string weapon = "?";
    for (const MeleeOption& o : plan.options()) {
        if (o.declaration.model == d.model && o.declaration.weapon_index == d.weapon_index &&
            o.declaration.profile_index == d.profile_index) {
            weapon = o.profile;
        }
    }
    std::string targets;
    for (const core::MeleeTarget& t : d.targets) {
        targets += (targets.empty() ? "" : ", ") + unit_name(gs, t.unit) + " x" + std::to_string(t.attacks);
    }
    return weapon + " -> " + targets;
}

// Buttons laid out left to right, wrapping onto a new line when the next one would not fit (D-030).
class ButtonRow {
public:
    // D-181 section 10: `hover` gives a button's one-sentence summary (a stratagem's, a rule's), shown on hover.
    explicit ButtonRow(const std::function<std::string(std::string_view)>* hover = nullptr)
        : min_x_(ImGui::GetCursorScreenPos().x),
          max_x_(ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x),
          hover_(hover) {}
    // `hover_key`: the text the one-sentence summary is looked up by, when the button shows less than its whole label
    // (a grouped item, D-190 part 3).
    bool button(const std::string& label, const std::string* hover_key = nullptr) {
        const ImGuiStyle& style = ImGui::GetStyle();
        const float w = ImGui::CalcTextSize(label.c_str()).x + style.FramePadding.x * 2.0f;
        if (!first_ && ImGui::GetItemRectMax().x + style.ItemSpacing.x + w <= max_x_) ImGui::SameLine();
        first_ = false;
        bool pressed = false;
        const float row = max_x_ - min_x_;
        if (w > row && row > style.FramePadding.x * 4.0f) {
            // Look A (D-190): a label wider than the action panel wraps inside a full-width button instead of being
            // cut off (the playability review's finding 3).
            const float wrap = row - style.FramePadding.x * 2.0f;
            const ImVec2 text = ImGui::CalcTextSize(label.c_str(), nullptr, false, wrap);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            pressed = ImGui::Button(("##" + label).c_str(), ImVec2(row, text.y + style.FramePadding.y * 2.0f));
            ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                                                ImVec2(at.x + style.FramePadding.x, at.y + style.FramePadding.y),
                                                ImGui::GetColorU32(ImGuiCol_Text), label.c_str(), nullptr, wrap);
        } else {
            pressed = ImGui::Button(label.c_str());
        }
        if (hover_ != nullptr && *hover_ && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            if (const std::string text = (*hover_)(hover_key != nullptr ? *hover_key : label); !text.empty()) {
                app::theme::begin_tooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
                ImGui::TextUnformatted(text.c_str());
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        return pressed;
    }

    // The next button starts a new line (after something else was drawn between buttons).
    void restart() { first_ = true; }
    [[nodiscard]] const std::function<std::string(std::string_view)>* hover() const { return hover_; }

private:
    float min_x_;
    float max_x_;
    const std::function<std::string(std::string_view)>* hover_ = nullptr;
    bool first_ = true;
};

// Look A (D-190, part 3): a long list of answers as headings with their items under them (group_choices); a heading
// opens on a click, and an ungrouped answer is a button as before. `pick` is called with the clicked label's index and
// `hovered` with the index under the mouse.
template <class Pick, class Hovered>
void grouped_buttons(ButtonRow& row, const std::vector<std::string>& labels, Pick pick, Hovered hovered) {
    const std::vector<ChoiceGroup> groups = group_choices(labels);
    for (const ChoiceGroup& g : groups) {
        if (g.heading.empty()) {
            const std::size_t i = g.indices.front();
            ImGui::PushID(static_cast<int>(i));
            if (row.button(labels[i])) pick(i);
            if (ImGui::IsItemHovered()) hovered(i);
            ImGui::PopID();
            continue;
        }
        ImGui::PushID(g.heading.c_str());
        if (groups.size() == 1) {
            // Look A (D-190, layout pass 2): a heading that holds every answer is a list, as the mockups draw a choice:
            // the heading small, then one full-width row per answer ("Termagants 1", not "select Termagants 1").
            // (the heading only when the decision's own headline doesn't name it already), two abreast when all fit.
            if (theme::upper(g_last_headline).find(theme::upper(g.heading)) == std::string::npos) {
                theme::section(theme::upper(g.heading).c_str());
            }
            const float full = ImGui::GetContentRegionAvail().x;
            const float col_gap = ImGui::GetStyle().ItemSpacing.y;
            const float half = (full - col_gap) * 0.5f;
            const bool two = g.items.size() > 3 && std::all_of(g.items.begin(), g.items.end(), [&](const std::string& item) {
                return ImGui::CalcTextSize(item.c_str()).x - ImGui::CalcTextSize("select ").x +
                           ImGui::GetStyle().FramePadding.x * 3.0f <= half;
            });
            for (std::size_t k = 0; k < g.items.size(); ++k) {
                const std::size_t i = g.indices[k];
                std::string shown = g.items[k];
                if (shown.rfind("select ", 0) == 0 && shown.size() > 7) {
                    shown.erase(0, 7);
                    if (shown.front() >= 'a' && shown.front() <= 'z') shown.front() = static_cast<char>(shown.front() - 'a' + 'A');
                }
                ImGui::PushID(static_cast<int>(i));
                if (two && k % 2 == 1) ImGui::SameLine(0.0f, col_gap);
                const ImVec2 at = ImGui::GetCursorScreenPos();
                const float w = two ? half : full;
                const float pad = ImGui::GetStyle().FramePadding.x * 1.5f;
                // A label wider than the panel wraps inside its row (the playability review's finding 3).
                const float wrap = std::max(1.0f, w - pad * 2.0f);
                const ImVec2 t = ImGui::CalcTextSize(shown.c_str(), nullptr, false, wrap);
                const float h = std::max(ImGui::GetFrameHeight() * 1.15f, t.y + ImGui::GetStyle().FramePadding.y * 2.0f);
                if (ImGui::Selectable("##row", false, ImGuiSelectableFlags_None, ImVec2(w, h))) pick(i);
                const bool over = ImGui::IsItemHovered();
                if (over) hovered(i);
                ImDrawList* dl = ImGui::GetWindowDrawList();
                dl->AddRect(at, ImVec2(at.x + w, at.y + h), ImGui::GetColorU32(over ? theme::kTextDim : theme::kLine));
                dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(at.x + pad, at.y + (h - t.y) * 0.5f),
                            ImGui::GetColorU32(theme::kText), shown.c_str(), nullptr, wrap);
                if (row.hover() != nullptr && *row.hover() && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                    if (const std::string text = (*row.hover())(labels[i]); !text.empty()) {
                        app::theme::tooltip("%s", text.c_str());
                    }
                }
                ImGui::PopID();
            }
            ImGui::PopID();
            row.restart();
            continue;
        }
        const std::string title = g.heading + ": " + std::to_string(g.items.size()) + " choices";
        // D-282's heading that holds every answer is the list above (layout pass 2), so a heading here starts closed.
        if (ImGui::TreeNodeEx(title.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) {
            ButtonRow inner(row.hover());
            for (std::size_t k = 0; k < g.items.size(); ++k) {
                const std::size_t i = g.indices[k];
                ImGui::PushID(static_cast<int>(i));
                if (inner.button(g.items[k], &labels[i])) pick(i);
                if (ImGui::IsItemHovered()) hovered(i);
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
        row.restart();
    }
}

// Whose input it is, in small capitals in the side's colour: "SIDE A · SPACE MARINES". Every decision's panel names it,
// for two players at one computer.
void acting_side(const core::GameState& gs, core::Side side) {
    const theme::FontScope font(theme::fonts().heading, 0.95f);
    const Color c = side_color(side);
    ImGui::TextColored(ImVec4(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, 1.0f), "%s",
                       theme::upper(std::string(side == core::Side::A ? "Side A" : "Side B") + " \u00b7 " + gs.side(side).name).c_str());
}

// The decision's headline, a little larger than the body text, after a tag in the colour of the side that
// must act (D-030): "Side A to act: Space Marines".
// M70: core's describe() starts with "Side A: ", which the tag already says, so the headline drops it (the decision's
// words and rule number stay). When the line is still wider than the column at 1.25x, it is drawn at the body size,
// and at that size it wraps rather than run under the buttons.
void headline(const core::GameState& gs, core::Side side, const std::string& text) {
    const std::string side_name = side == core::Side::A ? "Side A" : "Side B";
    std::string body = plain_text(text);  // D-181: no rule codes
    if (body.rfind(side_name + ": ", 0) == 0 && body.size() > side_name.size() + 2) {
        body.erase(0, side_name.size() + 2);
        if (body.front() >= 'a' && body.front() <= 'z') body.front() = static_cast<char>(body.front() - 'a' + 'A');
    }
    // Look A part 7 (D-190): the mockups' heading: whose input it is in small capitals in the side's colour, then what to
    // do in large plain text (no coloured button, no yellow line).
    g_last_headline = body;
    if (g_quiet_headline) return;
    acting_side(gs, side);
    const theme::FontScope font(theme::fonts().heading, 1.3f);
    ImGui::TextWrapped("%s", body.c_str());
    ImGui::Spacing();
}

// Whether the pinned button is drawn quiet, without Space (primary_button).
bool quiet_now(bool quiet) { return quiet || g_after_reset; }

// The bar's main action: full column width and taller than the other buttons. Look A part 7 (D-190): the one that Space
// answers (`keyed`) is the amber main action with its key on it ("Fire   [Space]"); another (ending the phase while a
// plan is open) is a plain full-width button, so only one button ever looks like the main action.
// `quiet`: pinned at the foot but neither amber nor Space's (ending a move in which nothing has moved; and every main
// action just after a Reset, so Z then Space never ends the phase: the recheck of 2026-12-27).
bool primary_button(const std::string& label, bool keyed, const char* tooltip = nullptr, bool quiet = false) {
    if (keyed && g_pin_label.empty()) {
        g_pin_label = label;
        g_pin_tooltip = tooltip != nullptr ? tooltip : "";
        g_pin_quiet = quiet_now(quiet);
        const bool pressed = g_pin_clicked == label && g_pin_clicked_step == g_pin_step;
        g_pin_clicked.clear();
        return pressed;
    }
    if (keyed) {
        ImGui::PushStyleColor(ImGuiCol_Button, theme::kAmber);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.949f, 0.737f, 0.373f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, theme::kAmberDark);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kBg);
        ImGui::PushStyleColor(ImGuiCol_Border, theme::kAmber);
    }
    const theme::FontScope font(theme::fonts().heading, 1.15f);
    const bool pressed = ImGui::Button((keyed ? label + "   [Space]" : label).c_str(),
                                       ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetFrameHeight() * 1.5f));
    if (keyed) ImGui::PopStyleColor(5);
    if (tooltip != nullptr) app::theme::item_tooltip("%s", tooltip);
    return pressed;
}

// D-190 part 23: a quiet action beside the pinned main one ("Reset  Z"); true when it was clicked last frame.
bool side_button(const std::string& label, const std::string& key, const std::string& tooltip = {}) {
    g_pin_sides.push_back({label, key, tooltip});
    const bool pressed = g_pin_side_clicked == label && g_pin_clicked_step == g_pin_step;
    if (pressed) g_pin_side_clicked.clear();
    return pressed;
}

// D-185 (the playability review's item 9): Enter or Space presses the bar's main button, unless a text field has the
// keyboard. The App turns the keys off while another window answers them (a dice card, a notice, the round summary:
// DecisionPanel::set_keys). One press acts once: the caller asks for one button per frame.
bool primary_key(bool keys) {
    if (!keys || g_after_reset || ImGui::GetIO().WantTextInput) return false;
    return ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false) ||
           ImGui::IsKeyPressed(ImGuiKey_Space, false);
}

// A letter key of a quiet action, without Ctrl (Ctrl+Z undoes) and never while a text field has the keyboard.
bool letter_key(bool keys, ImGuiKey key) {
    const ImGuiIO& io = ImGui::GetIO();
    return keys && !io.WantTextInput && !io.KeyCtrl && ImGui::IsKeyPressed(key, false);
}

// One line of a move's checks: a box (empty before anything moves, ticked green, crossed red, or the mission's bone
// diamond), its words, and under them the reason or the points.
void draw_check(const MoveCheck& check) {
    const float em = ImGui::GetFontSize();
    const float box = std::round(em * 1.05f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 q(p.x + box, p.y + box);
    const ImU32 ink = ImGui::GetColorU32(theme::kBg);
    const float w = std::max(1.5f, em * 0.12f);
    const auto at = [&](float x, float y) { return ImVec2(p.x + box * x, p.y + box * y); };
    switch (check.state) {
        case CheckState::Open: dl->AddRect(p, q, ImGui::GetColorU32(theme::kTextDim)); break;
        case CheckState::Good:
            dl->AddRectFilled(p, q, ImGui::GetColorU32(theme::kGood));
            dl->AddLine(at(0.24f, 0.52f), at(0.43f, 0.72f), ink, w);
            dl->AddLine(at(0.43f, 0.72f), at(0.78f, 0.30f), ink, w);
            break;
        case CheckState::Bad:
            dl->AddRectFilled(p, q, ImGui::GetColorU32(theme::kBad));
            dl->AddLine(at(0.28f, 0.28f), at(0.72f, 0.72f), ink, w);
            dl->AddLine(at(0.72f, 0.28f), at(0.28f, 0.72f), ink, w);
            break;
        case CheckState::Points:
            dl->AddRectFilled(p, q, ImGui::GetColorU32(theme::kBone));
            dl->AddQuadFilled(at(0.5f, 0.2f), at(0.8f, 0.5f), at(0.5f, 0.8f), at(0.2f, 0.5f), ink);
            break;
    }
    const float indent = box + em * 0.6f;
    ImGui::Indent(indent);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(check.text.c_str());
    if (!check.detail.empty()) {
        ImGui::TextColored(check.state == CheckState::Points ? theme::kBone : theme::kBad, "%s", check.detail.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::Unindent(indent);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
}

// An action drawn as a unit's row (draw_arrivals), so not among the buttons.
bool has_row(const core::GameState& gs, const core::GameAction& a) {
    return is_arrival(gs, a) || std::holds_alternative<core::action::StartDisembark>(a);
}

// D-030: the bar's two columns, the decision on the left and its buttons on the right. The right column is
// wide enough for `widest` (the primary button's label), within a third to a half of the bar.
bool begin_bar(const std::string& widest) {
    const float avail = ImGui::GetContentRegionAvail().x;
    const float label = ImGui::CalcTextSize(widest.c_str()).x + ImGui::GetStyle().FramePadding.x * 6.0f;
    // Look A (D-190): in the narrow action panel the buttons go under the decision (one column: the next column is the
    // next row), side by side only where the panel is wide.
    if (avail < ImGui::GetFontSize() * 36.0f) {
        if (!ImGui::BeginTable("##bar", 1)) return false;
        ImGui::TableSetupColumn("decision", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        return true;
    }
    const float right = std::clamp(label, avail * 0.3f, avail * 0.5f);
    if (!ImGui::BeginTable("##bar", 2, ImGuiTableFlags_BordersInnerV)) return false;
    ImGui::TableSetupColumn("decision", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("buttons", ImGuiTableColumnFlags_WidthFixed, right);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    return true;
}

}  // namespace

const std::string& DecisionPanel::last_headline() { return g_last_headline; }

void DecisionPanel::clear_headline() {
    g_last_headline.clear();
    g_pin_had = !g_pin_label.empty();
    g_pin_label.clear();
    g_pin_tooltip.clear();
    g_pin_disabled = false;
    g_pin_quiet = false;
    g_pin_sides.clear();
}

void DecisionPanel::set_quiet_headline(bool on) { g_quiet_headline = on; }

void DecisionPanel::set_headline(std::string text) { g_last_headline = std::move(text); }

bool DecisionPanel::pinned_last_frame() { return g_pin_had; }

std::vector<std::pair<std::string, std::string>> DecisionPanel::pinned_keys() {
    // A short name: what the button says before any bracket, colon or unit's name ("End Movement phase").
    const auto short_name = [](std::string label) {
        if (const std::size_t cut = label.find_first_of("(:"); cut != std::string::npos) label.resize(cut);
        while (!label.empty() && label.back() == ' ') label.pop_back();
        if (label.size() > 1 && label[0] >= 'A' && label[0] <= 'Z') label[0] = static_cast<char>(label[0] - 'A' + 'a');
        return label.size() > 24 ? std::string("go on") : label;
    };
    std::vector<std::pair<std::string, std::string>> keys;
    for (const PinSide& side : g_pin_sides) {
        if (!side.key.empty()) keys.push_back({side.key, short_name(side.label)});
    }
    if (!g_pin_label.empty() && !g_pin_disabled && !g_pin_quiet) keys.push_back({"Space", short_name(g_pin_label)});
    return keys;
}

void DecisionPanel::draw_pinned_main() {
    // Look A (D-190): the panel's foot: the quiet actions, each with its key ("Reset  Z"), then the amber main action
    // with Space ("Confirm move  Space"), which takes the width left.
    if (g_pin_label.empty()) {
        g_pin_clicked.clear();
        g_pin_side_clicked.clear();
        g_pin_hovered = false;
        ImGui::Dummy(ImVec2(0.0f, 0.0f));  // the caller moved the cursor to the foot: ImGui wants an item there
        return;
    }
    const float gap = std::round(ImGui::GetFontSize() * 0.5f);  // whole pixels: a frame between two loses part of its line
    const float height = std::round(ImGui::GetFrameHeight() * 1.6f);
    const float width = ImGui::GetContentRegionAvail().x;
    const std::size_t n = g_pin_sides.size();
    const float side_w = n == 0 ? 0.0f : std::round(width * (n == 1 ? 0.42f : 0.29f));
    for (const PinSide& side : g_pin_sides) {
        if (theme::quiet_button(side.label, side.key.c_str(), ImVec2(side_w, height))) {
            g_pin_side_clicked = side.label;
            g_pin_clicked_step = g_pin_step;
        }
        if (!side.tooltip.empty()) app::theme::item_tooltip("%s", side.tooltip.c_str());
        ImGui::SameLine(0.0f, gap);
    }
    const float main_w = width - static_cast<float>(n) * (side_w + gap);
    ImGui::BeginDisabled(g_pin_disabled);
    const ImVec2 main_size(main_w, height);
    if (g_pin_quiet ? theme::quiet_button(g_pin_label.c_str(), main_size)
                    : theme::main_button(g_pin_label, "Space", main_size)) {
        g_pin_clicked = g_pin_label;
        g_pin_clicked_step = g_pin_step;
    }
    g_pin_hovered = ImGui::IsItemHovered();
    ImGui::EndDisabled();
    if (!g_pin_tooltip.empty() && app::theme::begin_item_tooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
        ImGui::TextUnformatted(g_pin_tooltip.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
}

void DecisionPanel::sync(const GameSession& session) {
    if (synced_step_ == session.history().size()) return;
    synced_step_ = session.history().size();
    can_shoot_.clear();  // D-181 (item 8)
    view_ = make_decision_view(session.legal_offered());  // D-099: without the stratagems the side declines
    shots_.clear();
    melee_.reset();
    casualties_.reset();
    rerolls_ = RerollPicks(session.state());  // M61: inactive unless the decision is RerollWoundRolls
    retargets_ = RetargetPicks(session.state());  // M93: inactive unless the decision is RetargetAttacks
    stratagems_ = StratagemPicks(session.state());  // M95: inactive unless a reaction window is pending
    quiet_offer_ = quiet_windows_for(session.state(), session.legal_offered()).has_value();  // D-282: once a step
    sync_cards(session);                          // D-190 part 25
    missions_ = MissionPicks(session.state());      // M133: inactive unless a secondary choice or card selection
    auto_move_message_.clear();
    move_card_ = move_card(session.state());        // D-190 part 23: once a step (it forecasts the VP twice)
    for (const core::GameAction& t : view_.templates) {
        if (const auto* s = std::get_if<core::action::Shoot>(&t)) {
            shots_.emplace_back(session.state(), s->unit, s->type);
        } else if (const auto* f = std::get_if<core::action::Fight>(&t)) {
            melee_.emplace(session.state(), f->unit);
        } else if (const auto* c = std::get_if<core::action::OrderCasualties>(&t)) {
            casualties_.emplace(session.state(), c->target);
        }
    }
}

void DecisionPanel::sync_cards(const GameSession& session) {
    const core::GameState& gs = session.state();
    reaction_ = reaction_card(gs, stratagems_);
    reaction_pick_.reset();
    reaction_forecasts_.clear();
    reaction_frame_ = -2;  // a new card: its half second starts when it is drawn, even right after the last one
    // One answer only: it is picked, so Space uses it and Esc lets it happen.
    if (reaction_ && reaction_->offers.size() == 1 && reaction_->offers.front().choices.size() == 1) {
        reaction_pick_ = ReactionPick{};
    }
    secondary_ = secondary_choice(gs, view_.buttons);
    secondary_pick_.reset();
    orders_ = order_choice(gs);
    fight_order_ = fight_order(gs, you_, &session.log());
    named_areas_ = named_terrain_areas(gs, view_.buttons);
    // The units that can be picked to fight, each with its one way to (a unit with two is picked on the board).
    fighters_.clear();
    std::vector<core::UnitId> two_ways;
    for (const core::GameAction& a : view_.buttons) {
        const auto* f = std::get_if<core::action::SelectToFight>(&a);
        if (f != nullptr && !fighters_.emplace(f->unit, a).second) two_ways.push_back(f->unit);
    }
    for (const core::UnitId u : two_ways) fighters_.erase(u);
    one_fighter_ = two_ways.empty() && fighters_.size() == 1;
    charge_.reset();
    charge_dice_.reset();
    charge_only_.reset();
    charge_risk_.clear();
    charges_.clear();
    charger_.reset();
    // A unit can still make a move: Remain Stationary is what ending the phase does to it.
    can_move_ = std::any_of(view_.buttons.begin(), view_.buttons.end(), [](const core::GameAction& a) {
        const auto* m = std::get_if<core::action::StartMove>(&a);
        return m != nullptr && m->move_type != core::MoveType::RemainStationary;
    });
    if (const std::optional<core::UnitId> unit = picking_charge_targets(gs)) {
        charge_ = charge_card(gs, *unit);
        charge_risk_ = heroic_intervention_risk(gs, session.pending()->side);
        charge_dice_ = last_charge_dice(session.log(), *unit);
        // One legal set of targets: the charge is the panel's main action without a click on the board.
        std::size_t moves = 0;
        for (const core::GameAction& a : view_.buttons) {
            if (!std::holds_alternative<core::action::StartChargeMove>(a)) continue;
            charge_only_ = a;
            ++moves;
        }
        if (moves != 1) charge_only_.reset();
    } else if (session.pending() && std::holds_alternative<core::decision::Charge>(session.pending()->kind)) {
        std::vector<core::UnitId> units;
        for (const core::GameAction& a : view_.buttons) {
            const auto* d = std::get_if<core::action::DeclareCharge>(&a);
            if (d == nullptr || std::find(units.begin(), units.end(), d->unit) != units.end()) continue;
            units.push_back(d->unit);
            if (std::optional<ChargeCard> card = charge_card(gs, d->unit); card && !card->options.empty()) {
                charges_.push_back(std::move(*card));
            }
        }
        std::stable_sort(charges_.begin(), charges_.end(), [](const ChargeCard& a, const ChargeCard& b) {
            return a.options.front().percent > b.options.front().percent;
        });
    }
}

bool DecisionPanel::pick_charger(core::UnitId unit) {
    const bool listed =
        std::any_of(charges_.begin(), charges_.end(), [&](const ChargeCard& c) { return c.unit == unit; });
    if (listed) charger_ = unit;
    return listed;
}

std::optional<core::GameAction> DecisionPanel::draw_reaction(const GameSession& session) {
    // D-190 part 25, as the mockups' reaction: the moment, the stratagem large with its price, what it changes, and at
    // the foot "Let it happen" (Esc) and the amber "Use" (Space). With several to choose from none is picked for the
    // player, and Space does nothing until one is; and neither key answers in the window's first half second, so a key
    // still pressed for something else never spends CP.
    const core::GameState& gs = session.state();
    const ReactionCard& card = *reaction_;
    // The half second counts from when the card came into view: it may have waited behind a dice card or a notice, and the
    // key that closed that must not answer it.
    const int frame = ImGui::GetFrameCount();
    if (reaction_frame_ != frame - 1) reaction_since_ = ImGui::GetTime();
    reaction_frame_ = frame;
    std::optional<core::GameAction> chosen;
    std::optional<ReactionForecast> forecast;
    std::string effect;
    const ReactionChoice* choice = nullptr;
    if (reaction_pick_) {
        const ReactionOffer& offer = card.offers[reaction_pick_->offer];
        choice = &offer.choices[reaction_pick_->choice];
        const std::pair key{reaction_pick_->offer, reaction_pick_->choice};
        auto it = reaction_forecasts_.find(key);
        if (it == reaction_forecasts_.end()) {
            it = reaction_forecasts_.emplace(key, forecaster_ ? forecaster_(gs, choice->action) : std::nullopt).first;
        }
        forecast = it->second;
        effect = offer.effect;
        if (effect.empty() && hover_) effect = hover_(choice->label);
    }
    const ReactionDrawn drawn = draw_reaction_card(gs, card, reaction_pick_, forecast, effect);
    hovered_reaction_unit_ = drawn.hovered ? drawn.hovered : choice != nullptr ? std::optional(choice->unit) : std::nullopt;
    // D-282: a window that follows no roll comes back after each enemy move or fight; the player can decline the rest
    // of this phase's like it at once.
    if (quiet_offer_) {
        ImGui::Spacing();
        ButtonRow row(&hover_);
        if (row.button("Not again this phase")) {
            chosen = StratagemPicks::decline();
            quiet_requested_ = true;
        }
        app::theme::item_tooltip("Decline, and decline this offer by itself for the rest of this phase.");
    }
    const bool ready = ImGui::GetTime() - reaction_since_ > 0.5;
    const std::string price =
        reaction_pick_ ? card.offers[reaction_pick_->offer].price : std::string();
    const std::string yes = price.empty() ? "Use" : "Use \u00b7 " + price;
    const std::string no = card.reaction ? "Let it happen" : "Not now";
    const bool esc = keys_ && esc_ && ready && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (choice != nullptr && forecast && forecast->before == forecast->after) {
        // It changes nothing in the attacks it answers: declining is the main action, so Space never spends CP on it.
        const bool use = side_button(yes, "", "Use it all the same.");
        const bool decline = primary_button(no, true, "Use nothing here.");
        if (use) {
            chosen = choice->action;
        } else if (decline || esc || (ready && primary_key(keys_))) {
            chosen = StratagemPicks::decline();
        }
    } else {
        const bool use = primary_button(yes, true, choice == nullptr ? "Pick one first." : nullptr);
        if (choice == nullptr) g_pin_disabled = true;
        const bool decline = side_button(no, "Esc", "Use nothing here.");
        if (choice != nullptr && (use || (ready && primary_key(keys_)))) {
            chosen = choice->action;
        } else if (decline || esc) {
            chosen = StratagemPicks::decline();
        }
    }
    if (drawn.clicked) reaction_pick_ = drawn.clicked;
    set_headline(card.reaction ? "Your reaction: the bot waits for your answer." : "Use a stratagem or rule here?");
    return chosen;
}

std::optional<core::GameAction> DecisionPanel::draw_secondary() {
    // D-190 part 26: keeping the cards is the main action until one is picked; where one card is asked about
    // (scoring or redrawing it), the other answer always takes a click.
    // As a reaction's, the keys wait half a second, so one pressed for the step before never answers this one.
    const SecondaryChoice& c = *secondary_;
    const int frame = ImGui::GetFrameCount();
    if (reaction_frame_ != frame - 1) reaction_since_ = ImGui::GetTime();
    reaction_frame_ = frame;
    const bool ready = ImGui::GetTime() - reaction_since_ > 0.5;
    const std::optional<std::size_t> clicked = draw_secondary_choice(c, secondary_pick_);
    set_headline(c.question);
    const SecondaryOption* option = c.asks_about_one  ? &c.options.front()
                                    : secondary_pick_ ? &c.options[*secondary_pick_]
                                                      : nullptr;
    std::optional<core::GameAction> chosen;
    if (option == nullptr || c.asks_about_one) {
        const bool other = option != nullptr && side_button(c.verb, "");
        if (primary_button(c.keep, true) || (ready && primary_key(keys_))) chosen = c.keep_action;
        if (other) chosen = option->action;
    } else {
        const std::string yes = c.verb + " " + option->card;
        if (primary_button(yes, true) || (ready && primary_key(keys_))) chosen = option->action;
        if (side_button(c.keep, "Esc") ||
            (ready && keys_ && esc_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
            chosen = c.keep_action;
        }
    }
    if (clicked) secondary_pick_ = secondary_pick_ == clicked ? std::nullopt : clicked;
    return chosen;
}

std::vector<core::GameAction> DecisionPanel::draw(const GameSession& session,
                                                  std::optional<core::ModelId> selected_model,
                                                  BoardInteraction* board) {
    const core::GameState& gs = session.state();
    g_pin_step = session.history().size();  // look A (D-190): a pinned click counts only at the step it was made
    if (!session.pending()) {
        ImGui::TextWrapped("%s", gs.result ? sentence(plain_text(gs.result->reason)).c_str() : "Nothing to decide.");
        return {};
    }
    sync(session);
    // Reset puts the unit back and asks for a unit again, where Space would end the phase: not until something else is done.
    g_after_reset = !move_card_ && !session.history().empty() &&
                    std::holds_alternative<core::action::ResetUnitMove>(session.history().back().action);
    hovered_units_.clear();  // D-190 part 27: set again by the button under the mouse
    if (move_card_) return draw_move(session, *move_card_);
    if (fight_order_) {
        std::vector<core::UnitId> pickable;
        for (const auto& f : fighters_) pickable.push_back(f.first);
        const UnitRows rows = draw_fight_order(gs, *fight_order_, pickable);
        if (rows.hovered) hovered_units_ = {*rows.hovered};
        if (rows.clicked) return {fighters_.at(*rows.clicked)};
    }
    if (reaction_) {
        if (auto a = draw_reaction(session)) return {*a};
        return {};
    }
    if (secondary_) {
        if (auto a = draw_secondary()) return {*a};
        return {};
    }
    if (orders_) {
        if (auto a = draw_orders()) return {*a};
        return {};
    }
    if (board != nullptr && board->active()) return draw_board_mode(session, *board, selected_model);
    if (auto a = draw_sidebar_mode(session, selected_model)) return {*a};
    return {};
}

std::optional<core::GameAction> DecisionPanel::draw_orders() {
    // M211b (D-244): each Order once, with what it does, over a button per unit it can be issued to. Issuing no more has no
    // key: it would lose the Orders left.
    const OrderChoice& c = *orders_;
    std::optional<core::GameAction> chosen;
    {
        const theme::FontScope font(theme::fonts().heading, 0.95f);
        ImGui::TextColored(theme::kAmber, "%s", theme::upper(c.rule).c_str());
    }
    theme::heading(c.question.c_str(), 1.6f);
    set_headline(c.question);
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("%s", c.help.c_str());
    ImGui::PopStyleColor();
    for (std::size_t g = 0; g < c.groups.size(); ++g) {
        ImGui::PushID(static_cast<int>(g));
        ImGui::Spacing();
        ImGui::Spacing();
        theme::heading(c.groups[g].order.c_str(), 1.15f);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        ImGui::TextWrapped("%s", c.groups[g].effect.c_str());
        ImGui::PopStyleColor();
        ButtonRow row(&hover_);
        for (std::size_t i = 0; i < c.groups[g].answers.size(); ++i) {
            const OrderAnswer& a = c.groups[g].answers[i];
            ImGui::PushID(static_cast<int>(i));
            if (row.button(a.label)) chosen = a.action;
            if (ImGui::IsItemHovered()) hovered_units_ = {a.unit};
            ImGui::PopID();
        }
        ImGui::PopID();
    }
    if (primary_button(c.done, false, nullptr, true)) chosen = c.done_action;
    return chosen;
}

void DecisionPanel::note_hover(const core::GameState& gs, const core::GameAction& action) {
    if (ImGui::IsItemHovered()) hovered_units_ = action_units(gs, action);
}

std::optional<core::GameAction> DecisionPanel::draw_arrivals(const core::GameState& gs,
                                                             const std::vector<core::GameAction>& offered) {
    std::optional<core::GameAction> chosen;
    for (const ArrivalChooser& arrivals : {arrival_chooser(gs, offered), disembark_chooser(gs, offered)}) {
        if (arrivals.rows.empty()) continue;
        ImGui::Spacing();
        theme::section(arrivals.heading.c_str());
        for (std::size_t i = 0; i < arrivals.rows.size(); ++i) {  // one by one: a unit has a row for each way out
            ImGui::PushID(static_cast<int>(i));
            const UnitRows row = draw_deploy_rows(gs, arrivals.side, {arrivals.rows[i]});
            ImGui::PopID();
            if (row.sheet) sheet_requested_ = row.sheet;
            if (row.hovered) hovered_units_ = {*row.hovered};
            if (row.clicked) chosen = arrivals.actions[i];
        }
    }
    return chosen;
}

std::vector<core::GameAction> DecisionPanel::draw_move(const GameSession& session, const MoveCard& card) {
    // D-190 part 23 (the review of 2026-12-26), as the mockups' Movement and Charge panels: what moves and how far, the
    // checks as the models are dragged, and at the foot Reset (Z), Auto-place (A: a charge or fight move) and Confirm
    // (Space). While a charge or fight move can't end where it is, Auto-place is the main action: Space places the
    // models, and Space again confirms them.
    const core::GameState& gs = session.state();
    std::vector<core::GameAction> chosen;
    theme::section(card.heading.c_str());
    draw_matchup_title(gs, card.unit, card.targets);
    ImGui::TextDisabled("%s", card.line.c_str());
    set_headline(card.prompt);
    if (const std::optional<std::string> note = move_note(gs)) {
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        ImGui::TextWrapped("%s", plain_text(*note).c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    ImGui::Spacing();
    theme::section("CHECKS AS YOU DRAG");
    for (const MoveCheck& c : dragged_card_ ? dragged_card_->checks : card.checks) draw_check(c);
    if (!auto_move_message_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
        ImGui::TextWrapped("%s", auto_move_message_.c_str());
        ImGui::PopStyleColor();
    }

    std::optional<core::GameAction> commit;
    std::optional<core::GameAction> reset;
    ButtonRow row(&hover_);
    for (std::size_t i = 0; i < view_.buttons.size(); ++i) {
        const core::GameAction& a = view_.buttons[i];
        if (std::holds_alternative<core::action::CommitUnitMove>(a)) {
            commit = a;
        } else if (std::holds_alternative<core::action::ResetUnitMove>(a)) {
            reset = a;
        } else {
            ImGui::PushID(static_cast<int>(i));
            if (row.button(action_label(gs, a))) chosen = {a};
            note_hover(gs, a);
            ImGui::PopID();
        }
    }
    if (undo_step_available_ && row.button("Undo last step")) undo_step_requested_ = true;  // D-039

    const bool blocked = !card.problems.empty();
    const bool fight_move = auto_fight_move_available(gs);
    const bool can_auto = fight_move || auto_charge_move_available(gs);
    const auto auto_place = [&] {  // D-050, D-056: the player reviews it, then confirms
        std::vector<std::string> problems;
        if (fight_move) {
            AutoFightMove plan = auto_fight_move(gs);
            if (plan.ok()) chosen = std::move(plan.moves);
            problems = std::move(plan.problems);
        } else {
            AutoChargeMove plan = auto_charge_move(gs);
            if (plan.ok()) chosen = std::move(plan.moves);
            problems = std::move(plan.problems);
        }
        if (chosen.empty()) {
            auto_move_message_ = "Auto-place found no arrangement that works" +
                                 (problems.empty() ? std::string(".") : ": " + plain_text(problems.front()));
        }
    };
    if (reset) {
        if (side_button("Reset", "Z", "Put the unit back where it started.") || letter_key(keys_, ImGuiKey_Z)) {
            chosen = {*reset};
        }
    }
    const bool key = primary_key(keys_);
    const bool auto_main = can_auto && blocked && auto_move_message_.empty();
    if (can_auto && !auto_main) {
        if (side_button("Auto-place", "A", "Place the models for you, as close as they can get.") ||
            letter_key(keys_, ImGuiKey_A)) {
            auto_place();
        }
    }
    if (auto_main) {
        if (primary_button("Auto-place", true, "Place the models for you; look them over, then confirm.") || key ||
            letter_key(keys_, ImGuiKey_A)) {
            auto_place();
        }
    } else if (commit) {
        // Nothing dragged yet: the move can end as it is, but that isn't what to do next, so it isn't amber or Space's.
        const bool idle = !card.started && !can_auto;
        const std::string label = idle ? "Stay here" : card.targets.empty() ? "Confirm move" : "Confirm";
        const bool pressed = primary_button(label, true, nullptr, idle);
        if (blocked) {
            g_pin_disabled = true;
            g_pin_tooltip = "The move can't end here yet:";
            for (const std::string& p : card.problems) g_pin_tooltip += "\n\u2022 " + plain_text(p);
        } else if (pressed || (key && !idle)) {
            chosen = {*commit};
        }
    }
    return chosen;
}

std::optional<core::GameAction> DecisionPanel::draw_sidebar_mode(const GameSession& session,
                                                                 std::optional<core::ModelId> selected_model) {
    const core::GameState& gs = session.state();
    std::optional<core::GameAction> chosen;
    const DecisionView& view = view_;
    // D-051: casualties are picked on the board; without the board only the default order is offered.
    if (casualties_) {
        if (!begin_bar("Use default order")) return std::nullopt;
        headline(gs, session.pending()->side, decision_headline(gs, *session.pending()));
        ImGui::TextWrapped("Pick the casualties on the board, or use the default order.");
        ImGui::TableNextColumn();
        // D-058: the default order's wording on the button's hover (the pinned button's, at the panel's foot).
        if (primary_button("Use default order", true, kDefaultCasualtyOrderText) || primary_key(keys_)) {
            chosen = casualties_->action();
        }
        ImGui::EndTable();
        return chosen;
    }
    // M61 (D-072): [TWIN-LINKED] wound rolls to re-roll. The dice are picked in the pop-up; the bar offers the
    // engine's two answers (every failed die first, so --steps picks it, then none) and the picks.
    if (rerolls_.active()) {
        if (!begin_bar("Re-roll all failed (00)")) return std::nullopt;
        // A short headline (describe()'s full text is too wide for the bar beside its buttons).
        headline(gs, session.pending()->side, "Re-roll wound rolls? ([TWIN-LINKED], 24.38)");
        const std::string line = std::to_string(rerolls_.failed_count()) + " of " +
                                 std::to_string(rerolls_.dice().size()) + " wound rolls failed (need " +
                                 std::to_string(rerolls_.required()) +
                                 "+). Click dice in the pop-up to pick the ones to re-roll, or:";
        ImGui::TextWrapped("%s", line.c_str());
        ImGui::TableNextColumn();
        ButtonRow row(&hover_);
        for (std::size_t i = 0; i < view.buttons.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            if (row.button(action_label(gs, view.buttons[i]))) chosen = view.buttons[i];
            note_hover(gs, view.buttons[i]);
            ImGui::PopID();
        }
        if (rerolls_.custom() && row.button("Re-roll selected (" + std::to_string(rerolls_.selected().size()) + ")")) {
            chosen = rerolls_.action();
        }
        ImGui::EndTable();
        return chosen;
    }
    // M95 (D-096): a reaction window. The decline comes first (--steps takes it), then the stratagems; Command Re-roll's
    // die is picked on the dice (the rolled card or the window's pop-up).
    if (stratagems_.active()) {
        if (!begin_bar(stratagems_.decline_label())) return std::nullopt;
        headline(gs, session.pending()->side, stratagems_.headline());
        ImGui::TextWrapped("%s", plain_text(stratagems_.short_hint()).c_str());
        ImGui::TableNextColumn();
        ButtonRow row(&hover_);
        if (row.button(stratagems_.decline_label())) chosen = StratagemPicks::decline();
        if (stratagems_.offers(core::Stratagem::CommandReroll)) {
            ImGui::BeginDisabled(!stratagems_.reroll_ready());
            if (row.button(stratagems_.reroll_label())) chosen = stratagems_.command_reroll();
            ImGui::EndDisabled();
        }
        if (const auto bravery = stratagems_.insane_bravery()) {
            if (row.button(stratagems_.insane_bravery_label())) chosen = bravery;
            note_hover(gs, *bravery);
        }
        // M149 (D-151): a roll's stratagem with a 15.01.01 cost change (Command Re-roll's on the picked die).
        const std::vector<ReactionChoice> cheaper = stratagems_.discounted();
        for (std::size_t i = 0; i < cheaper.size(); ++i) {
            ImGui::PushID(static_cast<int>(600 + i));
            if (row.button(cheaper[i].label)) chosen = cheaper[i].action;
            note_hover(gs, cheaper[i].action);
            ImGui::PopID();
        }
        // M147 (D-149): the records' optional re-rolls and roll changes, one button per answer.
        const std::vector<RuleChoice>& rules = stratagems_.rule_choices();
        for (std::size_t i = 0; i < rules.size(); ++i) {
            ImGui::PushID(static_cast<int>(400 + i));
            if (row.button(rules[i].label)) chosen = rules[i].action;
            note_hover(gs, rules[i].action);
            ImGui::PopID();
        }
        // A window that follows no roll is draw_reaction's (D-190 part 25).
        ImGui::EndTable();
        return chosen;
    }
    // M97 (D-099): 15.05 / 15.06's selection: one button per enemy unit, each with its first legal model; hovering a
    // button outlines the enemy unit and the model on the board.
    hovered_effect_.reset();
    if (const std::vector<EffectChoice> effects = effect_choices(gs); !effects.empty()) {
        if (!begin_bar(effects.front().label)) return std::nullopt;
        headline(gs, session.pending()->side, effect_headline(gs));
        ImGui::TextWrapped("%s", effect_hint(gs).c_str());
        ImGui::TableNextColumn();
        ButtonRow row(&hover_);
        for (std::size_t i = 0; i < effects.size(); ++i) {
            ImGui::PushID(static_cast<int>(300 + i));
            if (row.button(effects[i].label)) chosen = effects[i].action;
            if (ImGui::IsItemHovered()) hovered_effect_ = effects[i];
            ImGui::PopID();
        }
        ImGui::EndTable();
        return chosen;
    }
    // M93 (D-093): new targets for the weapons whose target is gone, one row per weapon (an eligible unit or "lost").
    // The bar's buttons are the engine's answers (all at one unit, then none) and the picks.
    if (retargets_.active()) {
        if (!begin_bar("Retarget as picked")) return std::nullopt;
        headline(gs, session.pending()->side, "New targets? Their target is gone (04.03.03, D-093)");
        const std::vector<RetargetRow>& rows = retargets_.rows();
        for (std::size_t i = 0; i < rows.size(); ++i) {
            const RetargetRow& r = rows[i];
            ImGui::PushID(static_cast<int>(i));
            const std::string current = r.chosen ? unit_display_name(gs, r.options[*r.chosen]) : std::string("lost");
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
            if (ImGui::BeginCombo(r.weapon.c_str(), current.c_str())) {
                for (std::size_t k = 0; k < r.options.size(); ++k) {
                    const std::string name = unit_display_name(gs, r.options[k]);
                    if (ImGui::Selectable(name.c_str(), r.chosen == k)) retargets_.choose(i, k);
                }
                if (ImGui::Selectable("lost", !r.chosen)) retargets_.choose(i, std::nullopt);
                ImGui::EndCombo();
            }
            ImGui::PopID();
        }
        ImGui::TableNextColumn();
        ButtonRow row(&hover_);
        for (std::size_t i = 0; i < view.buttons.size(); ++i) {
            ImGui::PushID(static_cast<int>(100 + i));
            if (row.button(action_label(gs, view.buttons[i]))) chosen = view.buttons[i];
            note_hover(gs, view.buttons[i]);
            ImGui::PopID();
        }
        const core::action::RetargetAttacks picked = retargets_.action();
        const bool offered = std::find(view.buttons.begin(), view.buttons.end(), core::GameAction{picked}) != view.buttons.end();
        if (!offered && row.button("Retarget as picked (" + std::to_string(picked.retargets.size()) + ")")) chosen = picked;
        ImGui::EndTable();
        return chosen;
    }
    // M133 (D-135): the secondary choice and a card rule's selection, picked from lists.
    if (missions_.active()) return draw_mission_picks(session);
    // D-030: a lone button with no editor is the bar's main action, drawn large on the right.
    const bool lone = view.buttons.size() == 1 && view.templates.empty();
    if (!begin_bar(lone ? action_label(gs, view.buttons.front()) : std::string())) return std::nullopt;

    headline(gs, session.pending()->side, decision_headline(gs, *session.pending()));
    if (const std::optional<std::string> hint = decision_hint(gs)) ImGui::TextWrapped("%s", plain_text(*hint).c_str());  // M113
    bool deploy_hint = false;
    for (const core::GameAction& t : view.templates) {
        switch (*editor_kind(t)) {
            case EditorKind::Path:
                break;  // draw_move (D-190 part 23)
            case EditorKind::Deploy:
                if (is_arrival(gs, t)) break;  // a row of draw_arrivals below, which opens the placement editor
                deploy_hint = true;  // D-081: a human places by hand with draw_deploy (M76); here only the buttons
                break;
            case EditorKind::Shot:
                if (auto a = draw_shot_editor(session, std::get<core::action::Shoot>(t), selected_model)) chosen = a;
                break;
            case EditorKind::Melee:
                if (auto a = draw_melee_editor(session, std::get<core::action::Fight>(t), selected_model)) chosen = a;
                break;
            case EditorKind::Casualties:
                break;  // handled above (D-051)
        }
    }
    if (deploy_hint) {
        // M182a (D-201): the Defender first in a mission-pack game.
        ImGui::TextWrapped("%s Auto-place sets a unit up where the auto-layout puts it (D-079); a unit with no legal "
                           "spot left can't be set up and counts as destroyed.",
                           deployment_order_text(gs).c_str());
    }
    ImGui::TableNextColumn();
    std::vector<core::GameAction> offered = view.templates;
    offered.insert(offered.end(), view.buttons.begin(), view.buttons.end());
    if (const auto arriving = draw_arrivals(gs, offered)) chosen = arriving;
    std::vector<core::GameAction> buttons = view.buttons;
    if (!lone) std::erase_if(buttons, [&](const core::GameAction& a) { return has_row(gs, a); });
    // D-190 part 39: a unit just out of its TRANSPORT moves at once (18.04 Tactical): how, as the panel's foot.
    if (gs.flow.disembarked_move && !buttons.empty() &&
        std::all_of(buttons.begin(), buttons.end(), [](const core::GameAction& a) { return std::holds_alternative<core::action::StartMove>(a); })) {
        for (const core::GameAction& a : buttons) {
            const std::string label = action_label(gs, a);
            const std::string how = label.substr(0, label.find(" after disembarking"));
            if (std::get<core::action::StartMove>(a).move_type == core::MoveType::Normal) {
                if (primary_button(how, true) || primary_key(keys_)) chosen = a;
            } else if (side_button(how, "")) {
                chosen = a;
            }
        }
        buttons.clear();
    }
    if (lone) {
        // M211b (D-244): a Deathstrike's marker goes where the player clicks: core's suggested spot is quiet and Space never
        // takes it, while the panel lists what the spot under the mouse would hit.
        const bool suggested = placing_warhead(gs).has_value();
        if (primary_button(action_label(gs, view.buttons.front()), !suggested,
                           suggested ? "Or click the battlefield where the missile should land." : nullptr, suggested) ||
            (!suggested && primary_key(keys_))) {
            chosen = view.buttons.front();
        }
        if (g_pin_hovered) hovered_units_ = action_units(gs, view.buttons.front());  // as it was drawn last frame
    } else {
        ButtonRow row(&hover_);
        if (buttons.size() >= 7) {
            // Look A (D-190, part 3): a long list (a rule's targets, a stratagem per unit and cost) grouped.
            std::vector<std::string> labels;
            for (const core::GameAction& a : buttons) labels.push_back(action_label(gs, a));
            grouped_buttons(
                row, labels, [&](std::size_t i) { chosen = buttons[i]; },
                [&](std::size_t i) { hovered_units_ = action_units(gs, buttons[i]); });
        } else {
            for (std::size_t i = 0; i < buttons.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                const bool stay = std::holds_alternative<core::action::CancelDisembark>(buttons[i]);
                if (row.button(stay ? std::string("Stay in the transport") : action_label(gs, buttons[i]))) chosen = buttons[i];
                note_hover(gs, buttons[i]);
                ImGui::PopID();
            }
        }
    }
    ImGui::EndTable();
    return chosen;
}

// M133 (D-135): the secondary choice (Tactical, or two Fixed cards ticked in a list; hover a card for what it scores
// as a Fixed mission) and a card rule's selection (its candidates ticked, min to max). The answers are checked with
// core's validate_action before they are offered (GameSession::submit checks them again).
std::optional<core::GameAction> DecisionPanel::draw_mission_type_choice(const core::GameState& gs) {
    // D-190 part 39: the choice in few words, the cards that can be Fixed as rows with what each scores, and the answer at
    // the panel's foot: the two picked, else Tactical.
    if (!begin_bar({})) return std::nullopt;
    const float em = ImGui::GetFontSize();
    acting_side(gs, gs.pending->side);  // both players choose one after the other, from the same list
    theme::heading("Your secondary missions", 1.6f);
    ImGui::TextWrapped("Tactical: draw two of the %zu cards at the start of each of your Command phases.",
                       missions_.deck_names().size());
    ImGui::TextWrapped("Fixed: pick two cards below and keep them for the whole battle.");
    ImGui::TextDisabled("Secret until both players have chosen.");
    ImGui::Spacing();
    theme::section("FIXED CARDS");
    for (std::size_t i = 0; i < missions_.fixed_cards().size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        bool picked = missions_.fixed_picked(i);
        if (ImGui::Checkbox(missions_.fixed_cards()[i].c_str(), &picked)) missions_.toggle_fixed(i);
        ImGui::Indent(em * 1.9f);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
        for (const std::string& line : missions_.fixed_lines(i)) ImGui::TextWrapped("%s", line.c_str());
        ImGui::PopStyleColor();
        ImGui::Unindent(em * 1.9f);
        ImGui::Spacing();
        ImGui::PopID();
    }
    ImGui::TableNextColumn();
    std::optional<core::GameAction> chosen;
    const std::optional<core::GameAction> fixed = missions_.fixed_choice();
    if (fixed) {
        if (primary_button("Use these two", true, action_label(gs, *fixed).c_str()) || primary_key(keys_)) chosen = *fixed;
        if (side_button("Tactical", "", "Draw two cards each turn instead.")) chosen = MissionPicks::tactical();
    } else if (primary_button("Use Tactical missions", true, "Or tick two cards to use them as Fixed.") || primary_key(keys_)) {
        chosen = MissionPicks::tactical();
    }
    ImGui::EndTable();
    return chosen;
}

std::optional<core::GameAction> DecisionPanel::draw_mission_picks(const GameSession& session) {
    const core::GameState& gs = session.state();
    if (missions_.kind() == MissionPicks::Kind::SecondaryChoice) return draw_mission_type_choice(gs);
    std::optional<core::GameAction> chosen;
    if (!begin_bar({})) return std::nullopt;
    headline(gs, session.pending()->side, decision_headline(gs, *session.pending()));
    ImGui::TextWrapped("%s", missions_.hint().c_str());
    const std::size_t n = missions_.items().size();
    const int columns = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / (ImGui::GetFontSize() * 13.0f)));
    if (n > 0 && ImGui::BeginTable("##picks", columns, ImGuiTableFlags_SizingStretchSame)) {
        for (std::size_t i = 0; i < n; ++i) {
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(i));
            bool picked = missions_.items()[i].picked;
            if (ImGui::Checkbox(missions_.items()[i].label.c_str(), &picked)) missions_.toggle_item(i);
            if (const auto unit = missions_.item_unit(i); unit && ImGui::IsItemHovered()) hovered_units_ = {*unit};
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::TableNextColumn();
    const core::GameAction pick = missions_.selection();
    if (const std::optional<std::string> problem = MissionPicks::problem(gs, pick)) {
        ImGui::TextWrapped("%s", plain_text(*problem).c_str());
    } else if (primary_button("Select these (" + std::to_string(missions_.picked_count()) + ")", true,
                              action_label(gs, pick).c_str()) ||
               primary_key(keys_)) {
        chosen = pick;
    }
    ImGui::EndTable();
    return chosen;
}

std::vector<core::GameAction> DecisionPanel::draw_board_mode(const GameSession& session, BoardInteraction& board,
                                                             std::optional<core::ModelId> selected_model) {
    const core::GameState& gs = session.state();
    std::optional<core::GameAction> chosen;
    std::vector<core::GameAction> end_actions;
    const auto end = board.end_phase();
    if (!begin_bar(end ? end->label : std::string())) return {};

    // D-029: while picking a target the headline says so; otherwise it is the decision.
    const std::string prompt = board.prompt(gs);
    if (const CasualtyPicks* picks = board.casualty_picks(); picks != nullptr && picks->preview()) {
        // D-190 part 26: whose models take the damage, as its own card (D-051, D-058, D-069, D-185).
        const core::CasualtyPreview& preview = *picks->preview();
        draw_casualty_card(gs, picks->target(), preview.damage_left, preview.random_damage.has_value(),
                           preview.options.size() == 1);
        set_headline(picks->done() || preview.options.size() == 1 ? "Press Space to confirm the casualties."
                                                                  : "Click who takes the damage, or press Space.");
        std::optional<core::GameAction> main = board.confirm();
        std::string label = "Confirm casualties";
        for (const core::GameAction& a : board.step_buttons()) {
            if (main || !std::holds_alternative<core::action::OrderCasualties>(a)) continue;
            main = a;
            label = board.default_order_label();
        }
        const bool undo = board.can_undo_pick() && side_button("Undo pick", "");
        if (main && (primary_button(label, true) || primary_key(keys_))) chosen = *main;
        ImGui::EndTable();
        if (undo) {
            board.undo_pick(gs);
            return {};
        }
        if (chosen) return {*chosen};
        return {};
    }
    std::vector<core::UnitId> charging = board.chosen_targets();
    if (charge_ && charging.empty() && charge_only_) {
        charging = std::get<core::action::StartChargeMove>(*charge_only_).targets;
    }
    if (charge_) {
        // D-190 part 25: the charge's own card: who, how far, the roll, and what comes next.
        draw_charge_card(gs, *charge_, charging, charge_dice_, charge_risk_);
        set_headline(charging.empty() ? "Click who to charge." : "Press Space to charge, or click another target.");
    } else {
        headline(gs, session.pending()->side, prompt.empty() ? decision_headline(gs, *session.pending()) : prompt);
        ImGui::TextWrapped("%s", board.hint(gs).c_str());
    }
    // D-032: "Custom..." on a fight's target edits its melee weapons per model here (a shot's are the firing plan's,
    // D-190 part 29).
    MeleePlan* custom_fight = board.custom_melee() ? board.melee_plan() : nullptr;
    if (custom_fight != nullptr) draw_melee_grid(gs, *custom_fight, selected_model);
    ImGui::TableNextColumn();
    bool back = false;
    // The casualty card's amber button: the picks once they are complete, else the default order (Enter or Space).
    std::optional<std::pair<std::string, core::GameAction>> main_confirm;
    {
        ButtonRow row(&hover_);
        if (custom_fight != nullptr && row.button("Back")) back = true;
        // D-041: Cancel picking a shooting target (drops the shooter, as Esc does).
        if (board.can_cancel() && row.button("Cancel")) {
            back = true;
            cancel_requested_ = true;
        }
        if (const auto confirm = board.confirm()) {
            // D-042: a clicked model's removal for coherency is confirmed here; D-051: the picked casualties.
            std::string label = action_label(gs, *confirm);
            if (std::holds_alternative<core::action::RemoveModelForCoherency>(*confirm)) label = "Confirm: " + label;
            if (std::holds_alternative<core::action::OrderCasualties>(*confirm)) label = "Confirm casualties";
            // Look A (D-190): a chosen target's declaration, and picks that are complete, are the panel's main action, at
            // its foot and Space's (Joe's playtest: the button was easy to miss, so the charge seemed stuck).
            main_confirm = std::pair{label, *confirm};
        } else if (charge_only_ && board.chosen_targets().empty()) {
            main_confirm = std::pair{action_label(gs, *charge_only_), *charge_only_};
        } else if (one_fighter_ && !end) {
            // One unit can fight: Space picks it, as a click on it does.
            main_confirm = std::pair{"Fight with " + unit_name(gs, fighters_.begin()->first), fighters_.begin()->second};
        }
        // D-100 (M98): 15.05 / 15.06's selection keeps its buttons beside the board's clicks (the model chosen on the
        // board narrows them to its answers); hovering one outlines its enemy unit and model, as in the bar (M97).
        hovered_effect_.reset();
        const std::vector<EffectChoice> effects = board.effect_buttons(gs);
        for (std::size_t i = 0; i < effects.size(); ++i) {
            ImGui::PushID(static_cast<int>(300 + i));
            if (row.button(effects[i].label)) chosen = effects[i].action;
            if (ImGui::IsItemHovered()) hovered_effect_ = effects[i];
            ImGui::PopID();
        }
        std::vector<core::GameAction> steps = board.step_buttons();
        if (const auto arriving = draw_arrivals(gs, steps)) chosen = arriving;
        std::erase_if(steps, [&](const core::GameAction& a) { return has_row(gs, a); });
        // D-181 (item 8): at the Shoot step, a faction stratagem that would do nothing isn't offered
        // (shoot_step_stratagem_does_nothing; the cards beside the bar leave it out too, D-185).
        if (gs.pending && std::holds_alternative<core::decision::Shoot>(gs.pending->kind)) {
            std::erase_if(steps, [&](const core::GameAction& a) {
                const auto* use = std::get_if<core::action::UseStratagem>(&a);
                if (use == nullptr || core::is_core_stratagem(use->stratagem)) return false;
                const auto [it, added] = can_shoot_.try_emplace(use->unit.v, false);
                if (added) it->second = !shoot_step_stratagem_does_nothing(gs, a);
                return !it->second;
            });
        }
        hovered_reaction_unit_.reset();
        std::string group;  // look A (D-190, the layout pass): a faction stratagem's name over its targets' buttons
        for (std::size_t i = 0; i < steps.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            const std::string full_label = action_label(gs, steps[i]);
            std::string label = full_label;
            if (const auto* use = std::get_if<core::action::UseStratagem>(&steps[i]);
                use != nullptr && !core::is_core_stratagem(use->stratagem)) {
                // "LET THE GALAXY BURN (1CP): Havocs 3": the stratagem once as a heading, each target its own button.
                if (const std::size_t colon = label.find("): "); colon != std::string::npos) {
                    const std::string head = label.substr(0, colon + 1);
                    if (head != group) {
                        group = head;
                        row.restart();
                        ImGui::Spacing();
                        ImGui::TextColored(theme::kBone, "%s", head.c_str());
                    }
                    label = label.substr(colon + 3);
                }
            } else if (!group.empty()) {
                group.clear();
                row.restart();
                ImGui::Spacing();
            }
            // M211b (D-244): a unit selected to shoot with no weapon, for its target marker alone (D-240).
            const auto* no_shots = std::get_if<core::action::Shoot>(&steps[i]);
            if (!board.marker_only() || (no_shots != nullptr && !no_shots->shots.empty())) no_shots = nullptr;
            if (no_shots != nullptr) label = marker_only_label(gs, no_shots->unit);
            // A grouped stratagem's button shows its target alone; its summary is still looked up by the whole label.
            if (row.button(label, &full_label)) chosen = steps[i];
            note_hover(gs, steps[i]);
            if (no_shots != nullptr) {
                app::theme::item_tooltip("%s fires no weapon this phase: it only sets where its missile will land. It can't "
                                         "fire the missile in the same phase.",
                                         unit_player_name(gs, no_shots->unit).c_str());
            }
            // D-099 (M97): an Explosives button at the Shoot step: its unit is outlined in gold while hovered.
            if (const auto* use = std::get_if<core::action::UseStratagem>(&steps[i]);
                use != nullptr && use->stratagem == core::Stratagem::Explosives) {
                if (ImGui::IsItemHovered()) hovered_reaction_unit_ = use->unit;
                // M182a (D-201, M183's check): with the range a record sets (D-189).
                app::theme::item_tooltip("%s", explosives_tooltip(gs, use->unit).c_str());
            }
            // M149 (D-151): a faction stratagem at the Shoot step (Let the Galaxy Burn): its unit outlined while
            // hovered, its card in words (D-135).
            if (const auto* use = std::get_if<core::action::UseStratagem>(&steps[i]);
                use != nullptr && !core::is_core_stratagem(use->stratagem)) {
                if (ImGui::IsItemHovered()) hovered_reaction_unit_ = use->unit;
                app::theme::item_tooltip("%s", stratagem_card_line(gs, use->stratagem).c_str());
            }
            // M108 (D-110): a Start action button at the Shoot step: its unit outlined while hovered, the card on hover.
            if (const auto* start = std::get_if<core::action::StartAction>(&steps[i]);
                start != nullptr && start->action < gs.actions.size()) {
                if (ImGui::IsItemHovered()) hovered_reaction_unit_ = start->unit;
                app::theme::item_tooltip("%s", action_help(gs.actions[start->action]).summary.c_str());
            }
            ImGui::PopID();
        }
    }
    if (!charges_.empty()) {  // D-190 part 25: before a charge, who can and how likely each is
        const UnitRows rows = draw_charge_chances(gs, charges_, charger_);
        if (rows.hovered) hovered_reaction_unit_ = rows.hovered;
        if (rows.clicked) charger_ = charger_ == rows.clicked ? std::nullopt : rows.clicked;
        if (charger_ && !hovered_reaction_unit_) hovered_reaction_unit_ = charger_;  // the picked one stays ringed
        if (charger_) {
            // A second way to charge ([HARPOONED]) stays a button of its own.
            ButtonRow row(&hover_);
            for (const core::GameAction& a : view_.buttons) {
                const auto* d = std::get_if<core::action::DeclareCharge>(&a);
                if (d == nullptr || d->unit != *charger_) continue;
                if (!d->harpooned) {
                    main_confirm = std::pair{std::string("Roll to charge"), a};
                } else if (row.button(action_label(gs, a))) {
                    chosen = a;
                }
            }
            if (side_button("Cancel", "Esc", "Pick another unit.") ||
                (keys_ && esc_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
                charger_.reset();
            }
        }
    }
    // The main action when nothing is left to do on the board.
    // D-185 (item 9): Enter or Space presses the last of them: Fight while a custom plan is open, else the end.
    const bool key = primary_key(keys_);
    const bool editing = custom_fight != nullptr;
    if (main_confirm && (primary_button(main_confirm->first, true) || key)) chosen = main_confirm->second;
    // While a unit can still move or charge, ending the phase is a quiet button without a key: one press of Space lost
    // the whole phase.
    const bool units_left = can_move_ || !charges_.empty();
    const bool end_keyed = !editing && !main_confirm;
    // With a unit picked to charge, it isn't there at all (Cancel first): it stood right under the units' rows.
    if (end && !charger_ && (primary_button(end->label, end_keyed, nullptr, units_left) || (key && end_keyed && !units_left))) {
        end_actions = end->actions;
    }
    if (custom_fight != nullptr && (primary_button("Fight", true) || key)) {
        chosen = custom_fight->expand();
    }
    ImGui::EndTable();
    if (back) board.cancel();  // after drawing: the plans being edited belong to the board
    if (!end_actions.empty()) return end_actions;
    if (chosen) return {*chosen};
    return {};
}

namespace {

constexpr const char* kAutoRest = "Auto-place the rest";
constexpr const char* kAutoRestTooltip =
    "Set up each of your units still to place where the engine proposes, one at a time whenever it is your turn to set one "
    "up (the sides still alternate). A unit with no legal spot is left to you. Undo stops it.";

// As DecisionPanel::draw, which isn't called while a unit is placed: a pinned click counts only at the step it was made,
// and a Reset before the placement was opened (or in the last game) doesn't keep Space from placing.
void start_deploy_pins(const GameSession& session) {
    g_pin_step = session.history().size();
    g_after_reset = false;
}

}  // namespace

DecisionPanel::DeployPick DecisionPanel::draw_deploy_chooser(const GameSession& session) {
    DeployPick out;
    const core::GameState& gs = session.state();
    const std::optional<DeployChooser> chooser = deploy_chooser(gs);
    if (!chooser) return out;
    sync(session);
    start_deploy_pins(session);
    headline(gs, chooser->side, chooser->title);
    set_headline("Pick the unit to set up next, in the panel on the right.");
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("%s", chooser->line.c_str());
    ImGui::PopStyleColor();
    app::theme::item_tooltip("%s", plain_text(deployment_order_text(gs)).c_str());
    ImGui::Spacing();
    const UnitRows rows = draw_deploy_rows(gs, chooser->side, chooser->rows);
    out.unit = rows.clicked;
    out.sheet = rows.sheet;
    out.auto_rest = primary_button(kAutoRest, true, kAutoRestTooltip, true);
    return out;
}

DecisionPanel::DeployRequest DecisionPanel::draw_deploy(const GameSession& session, const DeployPlan& plan,
                                                        const std::vector<core::SetUpProblem>& problems) {
    const core::GameState& gs = session.state();
    if (!session.pending()) return DeployRequest::None;
    sync(session);
    start_deploy_pins(session);
    DeployRequest request = DeployRequest::None;
    // D-190 part 31: as the Movement panel: what is placed, core's verdict as checks, and at the foot the way back (Esc),
    // Reset (Z) and Place (Space or Enter).
    const DeployCard card = deploy_card(gs, plan, problems);
    theme::section(card.heading.c_str());
    draw_matchup_title(gs, card.unit, {});
    ImGui::TextDisabled("%s", card.line.c_str());
    set_headline(card.prompt);
    ImGui::Spacing();
    ImGui::Spacing();
    ButtonRow row(&hover_);
    // D-181 (item 2): the unit in 1 to 4 ranks, round where it stands now. Above the checks: their reasons come and
    // go, and the buttons must stay under the mouse.
    if (const int models = static_cast<int>(plan.models().size()); models > 1) {
        theme::section("FORMATION");
        for (int r = 1; r <= std::min(4, models); ++r) {
            ImGui::PushID(900 + r);
            if (row.button(std::to_string(r) + (r == 1 ? " rank" : " ranks"))) {
                request = DeployRequest::Ranks;
                deploy_ranks_ = r;
            }
            app::theme::item_tooltip("Set the unit out in %d %s where it stands, then drag it into place.", r,
                                     r == 1 ? "line" : "ranks");
            ImGui::PopID();
        }
        row.restart();
        ImGui::Spacing();
    }
    theme::section("CHECKS AS YOU DRAG");
    for (const MoveCheck& c : card.checks) draw_check(c);
    const DeployChoices choices = deploy_choices(view_.buttons, plan.unit());
    const bool deploying = std::holds_alternative<core::decision::DeployUnits>(session.pending()->kind);
    if (choices.cannot_set_up) {  // D-081: core finds no legal spot; the player still may
        // Only in the deployment is it destroyed: a unit a rule sets up goes back to where it was, or isn't added (D-175).
        const std::string text = deploying ? plain_text(cannot_set_up_text(gs, plan.unit()))
                                           : plain_text(action_label(gs, *choices.cannot_set_up)) + ".";
        ImGui::PushStyleColor(ImGuiCol_Text, kWarning);
        ImGui::TextWrapped("%s Or find a spot by hand.", text.c_str());
        ImGui::PopStyleColor();
        if (row.button("Can't be set up")) request = DeployRequest::CannotSetUp;
        app::theme::item_tooltip("%s", text.c_str());
        row.restart();
        ImGui::Spacing();
    }
    if (choices.auto_place) {
        if (row.button("Auto-place this unit") || letter_key(keys_, ImGuiKey_A)) request = DeployRequest::AutoPlace;
        app::theme::item_tooltip("Set it up where the engine proposes (A): Auto-place's spot, or the first legal spot it "
                                 "finds when that is taken.");
    }
    // M110 (D-112), M111, M168b: a unit from reserves, a TRANSPORT or a rule goes back to its decision's buttons; in the
    // deployment, back to the list while there is another unit to pick.
    if (deploying && row.button(kAutoRest)) request = DeployRequest::AutoPlaceRest;
    if (deploying) app::theme::item_tooltip("%s", kAutoRestTooltip);
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, theme::kTextDim);
    ImGui::TextWrapped("Drag the unit, or its diamond. Shift-drag moves one model. Q and E, or Shift and the wheel, turn it "
                       "while you drag.");
    ImGui::PopStyleColor();

    const bool back_to_list = deploying && !only_undeployed(gs, plan.side());
    if (!deploying || back_to_list) {
        const std::string label = back_to_list ? "Other unit" : "Back";
        if (side_button(label, "Esc", back_to_list ? "Pick another unit to set up first." : "Back to the decision.") ||
            (keys_ && esc_ && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
            request = DeployRequest::Back;
        }
    }
    if (side_button("Reset", "Z", "Put it back where it started: the engine's proposal, when it has one.") ||
        letter_key(keys_, ImGuiKey_Z)) {
        request = DeployRequest::Reset;
    }
    const bool pressed = primary_button("Place here", true);
    if (!problems.empty()) {
        g_pin_disabled = true;
        g_pin_tooltip = "It can't be set up here yet: every check above must be ticked.";
    } else if (pressed || primary_key(keys_)) {
        request = DeployRequest::Place;
    }
    return request;
}

std::optional<core::GameAction> DecisionPanel::draw_shot_editor(const GameSession& session,
                                                                const core::action::Shoot& tmpl,
                                                                std::optional<core::ModelId> selected_model) {
    const core::GameState& gs = session.state();
    auto it = std::find_if(shots_.begin(), shots_.end(),
                           [&](const ShotPlan& p) { return p.unit() == tmpl.unit && p.type() == tmpl.type; });
    if (it == shots_.end()) return std::nullopt;
    return draw_shot_plan(gs, *it, action_label(gs, tmpl), selected_model);
}

std::optional<core::GameAction> DecisionPanel::draw_shot_plan(const core::GameState& gs, ShotPlan& plan,
                                                              const std::string& title,
                                                              std::optional<core::ModelId> selected_model) {
    // The non-board fallback: the same grid as the custom-shot editor, then Shoot.
    std::optional<core::GameAction> chosen;
    if (!title.empty()) ImGui::TextUnformatted(title.c_str());
    draw_shot_grid(gs, plan, selected_model);
    ImGui::PushID(static_cast<int>(plan.unit().v * 10 + static_cast<unsigned>(plan.type())));
    if (ImGui::Button("Shoot")) chosen = plan.expand();
    ImGui::PopID();
    return chosen;
}

void DecisionPanel::draw_shot_grid(const core::GameState& gs, ShotPlan& plan,
                                   std::optional<core::ModelId> selected_model) {
    // D-031: one combo per model, in as many columns as fit across the bar. Each offers "Doesn't fire" and
    // every weapon and target that model can use (D-001); the model selected on the board is highlighted.
    ImGui::PushID(static_cast<int>(plan.unit().v * 10 + static_cast<unsigned>(plan.type())));
    // M111 (D-113): 24.14 Firing Deck: the embarked models' weapons the TRANSPORT can take, up to X (one per model);
    // picking one rebuilds the plan with it among the transport model's weapons.
    const core::Unit* transport = gs.find_unit(plan.unit());
    const std::optional<int> deck = transport != nullptr ? core::firing_deck_x(*transport) : std::nullopt;
    const std::vector<core::FiringDeckWeapon> deck_options =
        deck && plan.type() != core::ShootingType::Snap ? core::firing_deck_options(gs, plan.unit())
                                                         : std::vector<core::FiringDeckWeapon>{};
    if (!deck_options.empty()) {
        ImGui::Text("Firing Deck %d: up to %d embarked models lend a ranged weapon (24.14); the units embarked can't "
                    "shoot this turn.",
                    *deck, *deck);
        std::optional<std::vector<core::FiringDeckWeapon>> changed;
        for (std::size_t i = 0; i < deck_options.size(); ++i) {
            const core::FiringDeckWeapon& o = deck_options[i];
            bool on = std::find(plan.firing_deck().begin(), plan.firing_deck().end(), o) != plan.firing_deck().end();
            ImGui::PushID(static_cast<int>(1000 + i));
            if (ImGui::Checkbox(firing_deck_label(gs, o).c_str(), &on)) {
                changed = toggle_firing_deck(gs, plan.unit(), plan.firing_deck(), o, *deck);
            }
            ImGui::PopID();
        }
        if (changed) plan = ShotPlan(gs, plan.unit(), plan.type(), std::move(*changed));
    }
    const float cell = ImGui::GetFontSize() * 22.0f;
    const int columns = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / cell));
    const core::Unit* shooter = gs.find_unit(plan.unit());  // M76 audit: never dereferenced unchecked
    if (shooter != nullptr && ImGui::BeginTable("##shot_grid", columns, ImGuiTableFlags_SizingStretchSame)) {
        for (const core::Model& m : shooter->models) {
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(m.id.v));
            const bool selected = selected_model == m.id;
            const auto d = plan.declaration_for(m.id);
            const std::string now = d ? declaration_text(gs, plan, *d) : "doesn't fire";
            if (selected) ImGui::PushStyleColor(ImGuiCol_Text, kHighlight);
            ImGui::AlignTextToFramePadding();
            ImGui::Text("Model %u%s", m.id.v, selected ? " *" : "");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::BeginCombo("##choice", now.c_str())) {
                if (ImGui::Selectable("Doesn't fire", !d)) plan.override_model(m.id, std::nullopt);
                for (const ShotOption& o : plan.options_for(m.id)) {
                    if (ImGui::Selectable(shot_text(gs, o).c_str(), d && *d == o.declaration)) {
                        plan.override_model(m.id, o.declaration);
                    }
                }
                ImGui::EndCombo();
            }
            if (selected) ImGui::PopStyleColor();
            // D-071: a mixed loadout's default fires every weapon a model can (24.07); the combo picks one.
            const std::vector<core::ShotDeclaration> all = plan.declarations_for(m.id);
            for (std::size_t i = 1; i < all.size(); ++i) {
                ImGui::TextDisabled("  + %s", declaration_text(gs, plan, all[i]).c_str());
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
}

std::optional<core::GameAction> DecisionPanel::draw_melee_editor(const GameSession& session,
                                                                 const core::action::Fight& tmpl,
                                                                 std::optional<core::ModelId> selected_model) {
    // The non-board fallback: the same grid as the custom fight editor, then Fight.
    if (!melee_ || melee_->unit() != tmpl.unit) return std::nullopt;
    std::optional<core::GameAction> chosen;
    draw_melee_grid(session.state(), *melee_, selected_model);
    if (ImGui::Button("Fight")) chosen = melee_->expand();
    return chosen;
}

void DecisionPanel::draw_melee_grid(const core::GameState& gs, MeleePlan& plan,
                                    std::optional<core::ModelId> selected_model) {
    // D-032: one combo per model that can fight (every one must, D-021), in as many columns as fit. A model
    // whose weapon reaches more than one engaged unit can split its attacks (04.02) in a popup.
    ImGui::PushID(static_cast<int>(plan.unit().v));
    const float cell = ImGui::GetFontSize() * 24.0f;
    const int columns = std::max(1, static_cast<int>(ImGui::GetContentRegionAvail().x / cell));
    const core::Unit* fighter = gs.find_unit(plan.unit());  // M76 audit: never dereferenced unchecked
    if (fighter != nullptr && ImGui::BeginTable("##melee_grid", columns, ImGuiTableFlags_SizingStretchSame)) {
        for (const core::Model& m : fighter->models) {
            const auto d = plan.declaration_for(m.id);
            if (!d) continue;  // no enemy unit engaged with this model
            ImGui::TableNextColumn();
            ImGui::PushID(static_cast<int>(m.id.v));
            const bool selected = selected_model == m.id;
            // 04.02 Splitting Melee Attacks: the engaged targets of this model's weapon.
            std::vector<core::UnitId> targets;
            for (const MeleeOption& o : plan.main_options_for(m.id)) {
                if (o.declaration.weapon_index == d->weapon_index && o.declaration.profile_index == d->profile_index) {
                    targets.push_back(o.declaration.targets.front().unit);
                }
            }
            const bool can_split = targets.size() > 1;
            if (selected) ImGui::PushStyleColor(ImGuiCol_Text, kHighlight);
            ImGui::AlignTextToFramePadding();
            ImGui::Text("Model %u%s", m.id.v, selected ? " *" : "");
            ImGui::SameLine();
            const ImGuiStyle& style = ImGui::GetStyle();
            const float split_w = ImGui::CalcTextSize("Split...").x + style.FramePadding.x * 2.0f;
            ImGui::SetNextItemWidth(can_split ? -(split_w + style.ItemSpacing.x) : -FLT_MIN);
            if (ImGui::BeginCombo("##choice", melee_text(gs, *d, plan).c_str())) {
                for (const MeleeOption& o : plan.main_options_for(m.id)) {
                    if (ImGui::Selectable(melee_text(gs, o.declaration, plan).c_str(), *d == o.declaration)) {
                        plan.override_model(m.id, o.declaration);
                    }
                }
                ImGui::EndCombo();
            }
            if (selected) ImGui::PopStyleColor();
            if (can_split) {
                ImGui::SameLine();
                if (ImGui::Button("Split...")) ImGui::OpenPopup("##split");
                if (ImGui::BeginPopup("##split")) {
                    ImGui::TextDisabled("Model %u's attacks per target (04.02)", m.id.v);
                    core::MeleeDeclaration split = *d;
                    split.targets.clear();
                    bool changed = false;
                    for (const core::UnitId t : targets) {
                        int n = 0;
                        for (const core::MeleeTarget& mt : d->targets) {
                            if (mt.unit == t) n = mt.attacks;
                        }
                        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7.0f);
                        changed |= ImGui::InputInt(unit_name(gs, t).c_str(), &n);
                        if (n > 0) split.targets.push_back(core::MeleeTarget{t, n});
                    }
                    if (changed) plan.override_model(m.id, split);  // the engine checks the split when submitted
                    ImGui::EndPopup();
                }
            }
            // 24.11: [EXTRA ATTACKS] weapons are fought with as well (D-071).
            for (const core::MeleeDeclaration& x : plan.extra_declarations_for(m.id)) {
                ImGui::TextDisabled("  + %s (Extra Attacks)", melee_text(gs, x, plan).c_str());
            }
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::PopID();
}

}  // namespace wh40k::client
