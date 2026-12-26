#include "board_font.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <optional>

namespace wh40k::client {

namespace {

// The one font, loaded with the window and dropped with it (raylib's own resources are global in the same way).
std::optional<Font> g_board_font;

// Drawn from a large atlas, scaled down with bilinear filtering so every size reads smoothly.
constexpr int kAtlasSize = 48;

float spacing(int size) { return static_cast<float>(size) * 0.02f; }

}  // namespace

bool load_board_font(const std::filesystem::path& data_root) {
    unload_board_font();
    const std::filesystem::path file = data_root / "data" / "fonts" / "Barlow-SemiBold.ttf";
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return false;
    // Printable ASCII, Latin-1 (the middle dot and the multiplication sign the board's plates use, "WEST \u00B7 HELD",
    // "NE \u00D7", and the accents of datasheet names such as "Stornbr\u00F6w") and the general punctuation of
    // datasheet names (the curly apostrophe of "Shas\u2019ui", the non-breaking hyphen of "Leader\u2011beast"), so a
    // hovered unit's name on the board never shows "?".
    constexpr int kAscii = 0x7F - 0x20;
    constexpr int kLatin1 = 0x100 - 0xA0;
    constexpr int kPunctuation = 0x2028 - 0x2010;
    std::array<int, kAscii + kLatin1 + kPunctuation> codepoints{};
    std::size_t next = 0;
    for (int cp = 0x20; cp < 0x7F; ++cp) codepoints[next++] = cp;
    for (int cp = 0xA0; cp < 0x100; ++cp) codepoints[next++] = cp;
    for (int cp = 0x2010; cp < 0x2028; ++cp) codepoints[next++] = cp;
    Font font = LoadFontEx(file.string().c_str(), kAtlasSize, codepoints.data(), static_cast<int>(codepoints.size()));
    if (font.texture.id == 0 || font.glyphCount == 0) return false;
    SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
    g_board_font = font;
    return true;
}

void unload_board_font() {
    if (g_board_font) UnloadFont(*g_board_font);
    g_board_font.reset();
}

void board_text(const char* text, int x, int y, int size, Color colour) {
    if (!g_board_font) {
        DrawText(text, x, y, size, colour);
        return;
    }
    DrawTextEx(*g_board_font, text, Vector2{static_cast<float>(x), static_cast<float>(y)}, static_cast<float>(size),
               spacing(size), colour);
}

int board_text_width(const char* text, int size) {
    if (!g_board_font) return MeasureText(text, size);
    return static_cast<int>(
        std::lround(MeasureTextEx(*g_board_font, text, static_cast<float>(size), spacing(size)).x));
}

}  // namespace wh40k::client
