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
    // Printable ASCII, then the middle dot and the multiplication sign the board's plates use ("WEST \u00B7 HELD", "NE
    // \u00D7").
    std::array<int, 97> codepoints{};
    for (int i = 0; i < 95; ++i) codepoints[static_cast<std::size_t>(i)] = 32 + i;
    codepoints[95] = 0xB7;
    codepoints[96] = 0xD7;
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
