#pragma once

// D-183: writing a file the player keeps (a save, an army list, the settings, a replay) without ever leaving a damaged
// one: the text goes into "<path>.tmp" beside it, which replaces the file only once it is written whole. So a full disk
// or a write error leaves the old file as it was, and is reported.

#include <filesystem>
#include <string_view>

namespace wh40k::core {

// Writes `text` to `path` (its folder must exist), byte for byte. Throws DataError, naming `path`, when it can't be
// written whole; the file at `path` is then unchanged.
void write_text_file(const std::filesystem::path& path, std::string_view text);

}  // namespace wh40k::core
