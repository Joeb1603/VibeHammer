#include "theme.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <string>
#include <system_error>

#include <imgui_internal.h>  // BeginTooltipEx: a text tooltip in place of an earlier one, as ImGui::SetTooltip

namespace wh40k::client::app::theme {

namespace fs = std::filesystem;

namespace {

Fonts g_fonts;  // the client's one atlas (ImGui's own state is global too)

constexpr float kTextWidth = 24.0f;  // a text tooltip's wrap, in font sizes

// Where the next tooltip, up to `ems` font sizes wide, opens for an item of the action panel: to the panel's left
// (theme.hpp).
void place_tooltip(float ems) {
    const ImGuiViewport* screen = ImGui::GetMainViewport();
    const ImVec2 panel = ImGui::GetWindowPos();
    if (panel.x <= screen->Pos.x + screen->Size.x * 0.5f) return;
    // At a large UI scale the room there may be too narrow: then over the panel as far as it needs, not off the window's
    // left edge.
    const float width = ImGui::GetFontSize() * ems + ImGui::GetStyle().WindowPadding.x * 2.0f;
    const float right = std::max(panel.x - ImGui::GetFontSize() * 0.5f, screen->Pos.x + std::min(width, screen->Size.x));
    // Beside the item, as far down the tooltip as the item is down the window: its height isn't known yet, and so placed
    // any tooltip no taller than the window lies wholly in it (ImGui keeps a placed window where it is put). An item
    // scrolled partly out of view may have its middle outside the window: from the window's edge then.
    const bool item = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
    const float middle = item ? (ImGui::GetItemRectMin().y + ImGui::GetItemRectMax().y) * 0.5f : ImGui::GetMousePos().y;
    const float height = std::max(1.0f, screen->Size.y);
    const float down = std::clamp((middle - screen->Pos.y) / height, 0.0f, 1.0f);
    ImGui::SetNextWindowPos(ImVec2(right, screen->Pos.y + down * height), ImGuiCond_Always,
                            ImVec2(1.0f, down));
}

void show_tooltip(const char* fmt, va_list args) {
    place_tooltip(kTextWidth);
    if (!ImGui::BeginTooltipEx(ImGuiTooltipFlags_OverridePrevious, ImGuiWindowFlags_None)) return;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * kTextWidth);
    ImGui::TextV(fmt, args);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

ImFont* add_font(const fs::path& file, float size) {
    std::error_code error;
    if (!fs::exists(file, error)) return nullptr;
    return ImGui::GetIO().Fonts->AddFontFromFileTTF(file.string().c_str(), size);
}

}  // namespace

bool begin_tooltip(float ems) {
    place_tooltip(ems);
    return ImGui::BeginTooltip();
}

bool begin_item_tooltip(float ems) { return ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip) && begin_tooltip(ems); }

void item_tooltip(const char* fmt, ...) {
    if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) return;
    va_list args;
    va_start(args, fmt);
    show_tooltip(fmt, args);
    va_end(args);
}

void tooltip(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    show_tooltip(fmt, args);
    va_end(args);
}

void apply_style(ImGuiStyle& style) {
    style.WindowRounding = 0.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = 0.0f;
    style.PopupRounding = 0.0f;
    style.ScrollbarRounding = 0.0f;
    style.GrabRounding = 0.0f;
    style.TabRounding = 0.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;  // an unticked checkbox and an empty field are seen on any panel
    style.TabBorderSize = 0.0f;
    style.WindowPadding = ImVec2(10.0f, 10.0f);
    style.FramePadding = ImVec2(8.0f, 4.0f);
    style.ItemSpacing = ImVec2(8.0f, 5.0f);
    style.ScrollbarSize = 10.0f;
    style.SeparatorTextBorderSize = 1.0f;
    style.SeparatorTextPadding = ImVec2(0.0f, 4.0f);
    style.WindowTitleAlign = ImVec2(0.0f, 0.5f);

    ImVec4* c = style.Colors;
    c[ImGuiCol_Text] = kText;
    c[ImGuiCol_TextDisabled] = kTextDim;
    c[ImGuiCol_WindowBg] = kPanel;
    c[ImGuiCol_ChildBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_PopupBg] = kRaised;
    c[ImGuiCol_Border] = ImVec4(0.290f, 0.294f, 0.318f, 1.0f);  // look A part 7: frames and buttons edged visibly
    c[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_FrameBg] = kRaised;
    c[ImGuiCol_FrameBgHovered] = kHover;
    c[ImGuiCol_FrameBgActive] = kHover;
    c[ImGuiCol_TitleBg] = kPanel;
    c[ImGuiCol_TitleBgActive] = kRaised;
    c[ImGuiCol_TitleBgCollapsed] = kPanel;
    c[ImGuiCol_MenuBarBg] = kPanel;
    c[ImGuiCol_ScrollbarBg] = kPanel;
    c[ImGuiCol_ScrollbarGrab] = kLine;
    c[ImGuiCol_ScrollbarGrabHovered] = kHover;
    c[ImGuiCol_ScrollbarGrabActive] = kTextDim;
    c[ImGuiCol_CheckMark] = kAmber;
    c[ImGuiCol_SliderGrab] = kAmber;
    c[ImGuiCol_SliderGrabActive] = kAmber;
    // Look A part 7 (D-190): a button stands out from both sides' tinted action panel (Joe's playtest: "decline
    // button blends into background"): lighter than the panel, with a light edge (kButtonEdge, drawn as its border).
    c[ImGuiCol_Button] = ImVec4(0.180f, 0.184f, 0.204f, 1.0f);
    c[ImGuiCol_ButtonHovered] = ImVec4(0.250f, 0.255f, 0.282f, 1.0f);
    c[ImGuiCol_ButtonActive] = kAmberDark;
    c[ImGuiCol_Header] = kRaised;
    c[ImGuiCol_HeaderHovered] = kHover;
    c[ImGuiCol_HeaderActive] = kAmberDark;
    c[ImGuiCol_Separator] = kLine;
    c[ImGuiCol_SeparatorHovered] = kTextDim;
    c[ImGuiCol_SeparatorActive] = kAmber;
    c[ImGuiCol_ResizeGrip] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_ResizeGripHovered] = kLine;
    c[ImGuiCol_ResizeGripActive] = kAmber;
    c[ImGuiCol_Tab] = kPanel;
    c[ImGuiCol_TabHovered] = kHover;
    c[ImGuiCol_TabSelected] = kRaised;
    c[ImGuiCol_TabSelectedOverline] = kAmber;
    c[ImGuiCol_TabDimmed] = kPanel;
    c[ImGuiCol_TabDimmedSelected] = kRaised;
    c[ImGuiCol_PlotLines] = kTextDim;
    c[ImGuiCol_PlotHistogram] = kBone;
    c[ImGuiCol_TableHeaderBg] = kRaised;
    c[ImGuiCol_TableBorderStrong] = kLine;
    c[ImGuiCol_TableBorderLight] = ImVec4(kLine.x, kLine.y, kLine.z, 0.6f);
    c[ImGuiCol_TableRowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1.0f, 1.0f, 1.0f, 0.025f);
    c[ImGuiCol_TextSelectedBg] = ImVec4(kAmber.x, kAmber.y, kAmber.z, 0.30f);
    c[ImGuiCol_NavCursor] = kAmber;
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);
}

void load_fonts(const fs::path& data_root, float size) {
    const fs::path dir = data_root / "data" / "fonts";
    // Barlow has no arrows: each of its fonts takes the glyphs it lacks from JetBrains Mono ("Havocs → Tyrannofex").
    const auto with_arrows = [&](const char* file) {
        ImFont* font = add_font(dir / file, size);
        std::error_code error;
        const fs::path mono = dir / "JetBrainsMono.ttf";
        if (font != nullptr && fs::exists(mono, error)) {
            ImFontConfig merge;
            merge.MergeMode = true;
            ImGui::GetIO().Fonts->AddFontFromFileTTF(mono.string().c_str(), size, &merge);
        }
        return font;
    };
    g_fonts.text = with_arrows("Barlow-Regular.ttf");
    g_fonts.heading = with_arrows("BarlowCondensed-SemiBold.ttf");
    g_fonts.mono = add_font(dir / "JetBrainsMono.ttf", size);
    g_fonts.bold = with_arrows("Barlow-SemiBold.ttf");
    if (g_fonts.text) ImGui::GetIO().FontDefault = g_fonts.text;
}

const Fonts& fonts() {
    return g_fonts;
}

FontScope::FontScope(ImFont* font, float scale) {
    if (font == nullptr && scale == 1.0f) return;
    ImGui::PushFont(font, scale == 1.0f ? 0.0f : ImGui::GetStyle().FontSizeBase * scale);
    pushed_ = true;
}

FontScope::~FontScope() {
    if (pushed_) ImGui::PopFont();
}

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

void heading(const char* text, float scale, const ImVec4& colour) {
    const FontScope font(fonts().heading, scale);
    ImGui::TextColored(colour, "%s", text);
}

void section(const char* text) {
    const FontScope font(fonts().heading, 0.95f);
    ImGui::TextColored(kTextDim, "%s", text);
}

bool main_button(const std::string& label, const char* key, const ImVec2& size) {
    ImGui::PushStyleColor(ImGuiCol_Button, kAmber);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.949f, 0.737f, 0.373f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAmberDark);
    ImGui::PushStyleColor(ImGuiCol_Text, kBg);
    ImGui::PushStyleColor(ImGuiCol_Border, kAmber);
    const FontScope font(fonts().heading, 1.2f);
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::Button(("##main" + label).c_str(), size);
    ImGui::PopStyleColor(5);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 ink = ImGui::GetColorU32(ImGui::GetItemFlags() & ImGuiItemFlags_Disabled ? kAmberDark : kBg);
    ImVec2 key_size(0.0f, 0.0f);
    if (key != nullptr) {
        const FontScope mono(fonts().mono, 0.75f);
        key_size = ImGui::CalcTextSize(key);
    }
    const float pad = ImGui::GetFontSize() * 0.35f;
    std::string shown = label;
    const float room = size.x - pad * 4.0f - key_size.x;
    if (ImGui::CalcTextSize(shown.c_str()).x > room) {
        const float dots = ImGui::CalcTextSize("...").x;
        std::size_t n = shown.size();
        while (n > 0 && ImGui::CalcTextSize(shown.c_str(), shown.c_str() + n).x + dots > room) {
            --n;
            while (n > 0 && (static_cast<unsigned char>(shown[n]) & 0xC0) == 0x80) --n;
        }
        shown = shown.substr(0, n) + "...";
        item_tooltip("%s", label.c_str());
    }
    const ImVec2 text = ImGui::CalcTextSize(shown.c_str());
    const float total = text.x + (key != nullptr ? pad * 3.0f + key_size.x : 0.0f);
    const float x = at.x + std::max(pad, (size.x - total) * 0.5f);
    dl->AddText(ImVec2(x, at.y + (size.y - text.y) * 0.5f), ink, shown.c_str());
    if (key != nullptr) {
        const ImVec2 k0(x + text.x + pad * 1.5f, at.y + (size.y - key_size.y) * 0.5f - pad * 0.3f);
        const ImVec2 k1(k0.x + key_size.x + pad, k0.y + key_size.y + pad * 0.6f);
        dl->AddRect(k0, k1, ink, 0.0f, ImDrawFlags_None, 1.2f);
        const FontScope mono(fonts().mono, 0.75f);
        dl->AddText(ImVec2(k0.x + pad * 0.5f, k0.y + pad * 0.3f), ink, key);
    }
    return pressed;
}

bool quiet_button(const std::string& label, const char* key, const ImVec2& size) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const bool pressed = quiet_button(("##quiet" + label).c_str(), size);
    const FontScope font(fonts().heading, 1.1f);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool off = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0;
    const ImU32 ink = ImGui::GetColorU32(off ? kLine : kText);
    const ImU32 dim = ImGui::GetColorU32(off ? kLine : kTextDim);
    ImVec2 key_size(0.0f, 0.0f);
    {
        const FontScope mono(fonts().mono, 0.75f);
        key_size = ImGui::CalcTextSize(key);
    }
    const float pad = ImGui::GetFontSize() * 0.35f;
    const ImVec2 text = ImGui::CalcTextSize(label.c_str());
    // A button too narrow for both keeps its words and drops the key.
    const bool chip = key[0] != '\0' && text.x + pad * 4.0f + key_size.x <= size.x;  // no key: no chip
    const float total = text.x + (chip ? pad * 2.5f + key_size.x : 0.0f);
    const float x = at.x + std::max(pad * 0.5f, (size.x - total) * 0.5f);
    dl->AddText(ImVec2(x, at.y + (size.y - text.y) * 0.5f), ink, label.c_str());
    if (chip) {
        const ImVec2 k0(x + text.x + pad * 1.5f, at.y + (size.y - key_size.y) * 0.5f - pad * 0.3f);
        const ImVec2 k1(k0.x + key_size.x + pad, k0.y + key_size.y + pad * 0.6f);
        dl->AddRect(k0, k1, dim, 0.0f, ImDrawFlags_None, 1.0f);
        const FontScope mono(fonts().mono, 0.75f);
        dl->AddText(ImVec2(k0.x + pad * 0.5f, k0.y + pad * 0.3f), dim, key);
    }
    return pressed;
}

bool quiet_button(const char* label, const ImVec2& size) {
    ImGui::PushStyleColor(ImGuiCol_Button, kPanel);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kRaised);
    ImGui::PushStyleColor(ImGuiCol_Border, kTextDim);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    const FontScope font(fonts().heading, 1.1f);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    return pressed;
}

ImU32 ink(const ImVec4& c, float alpha) { return ImGui::GetColorU32(ImVec4(c.x, c.y, c.z, c.w * alpha)); }

void wordmark(float scale) {
    const float gap = ImGui::GetFontSize() * 0.088f * scale;
    const FontScope font(fonts().heading, scale);
    ImVec2 at = ImGui::GetCursorScreenPos();
    const float x = at.x;
    for (const char* c = "VIBEHAMMER"; *c != '\0'; ++c) {
        ImGui::GetWindowDrawList()->AddText(at, ink(kText), c, c + 1);
        at.x += ImGui::CalcTextSize(c, c + 1).x + gap;
    }
    ImGui::Dummy(ImVec2(at.x - x, ImGui::GetFontSize()));
}

void text_right(const std::string& text, float right, float y, const ImVec4& colour) {
    ImGui::GetWindowDrawList()->AddText(ImVec2(right - ImGui::CalcTextSize(text.c_str()).x, y), ink(colour), text.c_str());
}

bool link(const char* id, const std::string& text, const ImVec4& colour) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::CalcTextSize(text.c_str());
    const bool pressed = ImGui::InvisibleButton(id, size);
    const bool over = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddText(at, ink(over ? kText : colour), text.c_str());
    if (over) dl->AddLine(ImVec2(at.x, at.y + size.y), ImVec2(at.x + size.x, at.y + size.y), ink(kText));
    return pressed;
}

bool segment(const char* text, bool chosen, bool first) {
    if (!first) ImGui::SameLine(0.0f, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, chosen ? kHover : kBg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kHover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kRaised);
    ImGui::PushStyleColor(ImGuiCol_Border, kLine);
    ImGui::PushStyleColor(ImGuiCol_Text, chosen ? kText : kTextDim);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);
    const float em = ImGui::GetFontSize();
    const bool pressed = ImGui::Button(text, ImVec2(ImGui::CalcTextSize(text).x + em * 1.8f, em * 2.1f));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(5);
    return pressed && !chosen;
}

float segment_width(const char* text) { return ImGui::CalcTextSize(text).x + ImGui::GetFontSize() * 1.8f; }

bool toggle(const char* name, const char* note, bool& value, const char* help) {
    const float em = ImGui::GetFontSize();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = std::round(em * 2.1f);
    const bool pressed = ImGui::InvisibleButton(name, ImVec2(w, h));
    const bool over = ImGui::IsItemHovered();
    item_tooltip("%s", help);
    if (pressed) value = !value;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float text_y = at.y + (h - em) * 0.5f;
    dl->AddText(ImVec2(at.x, text_y), ink(kText), name);
    const float sw = em * 2.0f;
    const float sh = em * 1.05f;
    const ImVec2 s0(at.x + w - sw, at.y + (h - sh) * 0.5f);
    const float note_x = at.x + ImGui::CalcTextSize(name).x + em;
    if (note[0] != '\0' && note_x + ImGui::CalcTextSize(note).x < s0.x - em * 0.5f) {
        dl->AddText(ImVec2(note_x, text_y), ink(kTextDim), note);
    }
    dl->AddRectFilled(s0, ImVec2(s0.x + sw, s0.y + sh), ink(value ? kAmber : over ? kHover : kLine),
                      sh * 0.5f);
    const float cx = value ? s0.x + sw - sh * 0.5f : s0.x + sh * 0.5f;
    dl->AddCircleFilled(ImVec2(cx, s0.y + sh * 0.5f), sh * 0.38f, ink(value ? kBg : kTextDim));
    dl->AddLine(ImVec2(at.x, at.y + h), ImVec2(at.x + w, at.y + h), ink(kLine, 0.6f));
    return pressed;
}

}  // namespace wh40k::client::app::theme
