#include "theme.hpp"

#include <cctype>
#include <system_error>

namespace wh40k::client::app::theme {

namespace fs = std::filesystem;

namespace {

Fonts g_fonts;  // the client's one atlas (ImGui's own state is global too)

ImFont* add_font(const fs::path& file, float size) {
    std::error_code error;
    if (!fs::exists(file, error)) return nullptr;
    return ImGui::GetIO().Fonts->AddFontFromFileTTF(file.string().c_str(), size);
}

}  // namespace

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
    g_fonts.text = add_font(dir / "Barlow-Regular.ttf", size);
    g_fonts.heading = add_font(dir / "BarlowCondensed-SemiBold.ttf", size);
    g_fonts.mono = add_font(dir / "JetBrainsMono.ttf", size);
    g_fonts.bold = add_font(dir / "Barlow-SemiBold.ttf", size);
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

}  // namespace wh40k::client::app::theme
