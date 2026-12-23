#pragma once

// Look A (D-190): the board's text in the client's own font (Barlow SemiBold, data/fonts/), drawn with raylib. Until it
// is loaded, or when the file is missing, raylib's default bitmap font is used, as before.

#include <raylib.h>

#include <filesystem>

namespace wh40k::client {

// Loads the font once the window exists; false (and the default font kept) when the file can't be read.
bool load_board_font(const std::filesystem::path& data_root);
void unload_board_font();

// DrawText and MeasureText in the board's font, `size` the text's height in pixels.
void board_text(const char* text, int x, int y, int size, Color colour);
[[nodiscard]] int board_text_width(const char* text, int size);

}  // namespace wh40k::client
