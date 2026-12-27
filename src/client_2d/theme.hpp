#pragma once

// Look A (D-190): the client's flat dark theme. One palette, square corners and thin lines, three fonts. Every colour
// a screen draws with comes from here, so the look stays one system.

#include <filesystem>
#include <string>

#include <imgui.h>

namespace wh40k::client::app::theme {

// The palette, as ImGui colours. Amber marks only the main action; bone marks the mission's points.
inline constexpr ImVec4 kBg{0.067f, 0.071f, 0.078f, 1.0f};          // #111214, behind the board
inline constexpr ImVec4 kPanel{0.094f, 0.098f, 0.110f, 1.0f};       // #18191c
inline constexpr ImVec4 kRaised{0.125f, 0.129f, 0.145f, 1.0f};      // #202125, a card on a panel
inline constexpr ImVec4 kHover{0.165f, 0.169f, 0.188f, 1.0f};       // #2a2b30
inline constexpr ImVec4 kLine{0.200f, 0.204f, 0.220f, 1.0f};        // #333438, dividers and borders
inline constexpr ImVec4 kText{0.906f, 0.886f, 0.843f, 1.0f};        // #e7e2d7
inline constexpr ImVec4 kTextDim{0.580f, 0.565f, 0.537f, 1.0f};     // #949089
inline constexpr ImVec4 kAmber{0.890f, 0.651f, 0.235f, 1.0f};       // #e3a63c, the main action
inline constexpr ImVec4 kAmberDark{0.420f, 0.310f, 0.110f, 1.0f};   // a pressed or selected amber
inline constexpr ImVec4 kBone{0.847f, 0.784f, 0.608f, 1.0f};        // #d8c89b, mission points
inline constexpr ImVec4 kSideA{0.357f, 0.576f, 0.827f, 1.0f};       // #5b93d3
inline constexpr ImVec4 kSideB{0.816f, 0.345f, 0.235f, 1.0f};       // #d0583c
inline constexpr ImVec4 kGood{0.490f, 0.741f, 0.455f, 1.0f};        // #7dbd74, passed, usable
inline constexpr ImVec4 kBad{0.871f, 0.384f, 0.333f, 1.0f};         // #de6255, failed, refused

// The background behind the board, as 0-255 channels for raylib.
struct Rgb {
    unsigned char r, g, b;
};
inline constexpr Rgb kBgRgb{17, 18, 20};

// Look A's ImGui style at scale 1: the palette, square corners, one-pixel borders.
void apply_style(ImGuiStyle& style);

// The three fonts, loaded from data/fonts/ (null when a file is missing: ImGui's default is used then).
struct Fonts {
    ImFont* text = nullptr;
    ImFont* heading = nullptr;  // Barlow Condensed, for titles and the phase track
    ImFont* mono = nullptr;     // JetBrains Mono, for numbers that line up
    ImFont* bold = nullptr;     // Barlow SemiBold
};
// Loads them into ImGui's atlas and makes the text font the default. Call once, after ImGui is set up.
void load_fonts(const std::filesystem::path& data_root, float size);
[[nodiscard]] const Fonts& fonts();

// A heading in Barlow Condensed at `scale` times the text size, in `colour`.
void heading(const char* text, float scale = 1.25f, const ImVec4& colour = kText);
// A small upper-case label in the dim colour, as the panels' section titles.
void section(const char* text);

// Look A (D-190): the amber main action, its label centred in the heading font with its key in a dark chip on the
// right ("Fire  Space"); a label too wide is cut with "..." and whole on hover. True when pressed.
bool main_button(const std::string& label, const char* key, const ImVec2& size);
// A quiet button beside it: outlined, the panel's colour.
bool quiet_button(const char* label, const ImVec2& size);
// The same with its key in a chip ("Reset  Z"); the chip is left out where the button is too narrow for it.
bool quiet_button(const std::string& label, const char* key, const ImVec2& size);

// The tooltips of every screen, in place of ImGui's: in the action panel (the window's right half) they open to its left,
// over the board, so they neither run off the window nor cover the buttons under the item (where there is too
// little room for them, only as far as they need). `ems`: the widest the tooltip gets (its wrap), in font sizes. When
// these return true, end with ImGui::EndTooltip.
bool begin_tooltip(float ems = 34.0f);
bool begin_item_tooltip(float ems = 34.0f);  // while the last item is hovered
// A text, wrapped, in place of a tooltip already shown this frame (as ImGui::SetTooltip).
void item_tooltip(const char* fmt, ...) IM_FMTARGS(1);  // the last item's, while it is hovered
void tooltip(const char* fmt, ...) IM_FMTARGS(1);       // now

// The rest of look A's small pieces, for the full-screen pages (the start screen, the army builder). D-190 part 33.
[[nodiscard]] ImU32 ink(const ImVec4& colour, float alpha = 1.0f);
// "VIBEHAMMER", spaced out, at the cursor.
void wordmark(float scale);
// A text ending at `right`, at the height `y` (window pixels), in the current font.
void text_right(const std::string& text, float right, float y, const ImVec4& colour);
// A text that acts as a button: "CHANGE \u203a".
bool link(const char* id, const std::string& text, const ImVec4& colour);
// One choice of a row of joined boxes ("Incursion \u00b7 1000 | Strike Force \u00b7 2000"), and its width. True when picked.
bool segment(const char* text, bool chosen, bool first);
[[nodiscard]] float segment_width(const char* text);
// A setting with its switch on the right, a few words beside its name and the rest on hover. True when switched.
bool toggle(const char* name, const char* note, bool& value, const char* help);

// Upper case (ASCII), for the small labels.
[[nodiscard]] std::string upper(std::string text);

// Pushes the font (if loaded) for a scope.
class FontScope {
public:
    FontScope(ImFont* font, float scale = 1.0f);
    ~FontScope();
    FontScope(const FontScope&) = delete;
    FontScope& operator=(const FontScope&) = delete;

private:
    bool pushed_ = false;
};

}  // namespace wh40k::client::app::theme
