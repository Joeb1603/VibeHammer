#pragma once

// M129 (D-131): the terrain editor's window (--layout-editor <file>): a layout file's objectives, terrain areas and
// features drawn over its deployment map's zones and, optionally, over a reference image of the layout (a gdmissions
// layout PNG, --reference), edited with the mouse, the keys and the side panel's fields, and saved as the file. The
// document and its operations are LayoutEditor's (logic/layout_editor.hpp); this file only draws and reads input.

#include <array>
#include <filesystem>
#include <optional>
#include <string>

namespace wh40k::client {

struct LayoutEditorOptions {
    std::string file;                                  // the layout file (made on Save when it does not exist)
    std::optional<std::string> reference;              // --reference <png>
    std::optional<std::array<int, 4>> reference_board; // --reference-board x0,y0,x1,y1: the battlefield's pixels
    std::optional<std::string> screenshot;             // --screenshot <png>: a few frames, then save and exit
    std::optional<std::size_t> select;                 // --select <n>: select the n-th item (items() order)
};

// Runs the editor until its window is closed (the raylib window and rlImGui are set up by main). Returns main's exit
// code: 0, or 2 when the file can't be read.
int run_layout_editor(const LayoutEditorOptions& options, const std::filesystem::path& repo_root, float ui_scale);

}  // namespace wh40k::client
