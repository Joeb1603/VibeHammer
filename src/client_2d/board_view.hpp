#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <raylib.h>

#include "camera.hpp"
#include "core/geometry/pose.hpp"
#include "core/state/game_state.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

[[nodiscard]] Color to_color(Rgb rgb);
[[nodiscard]] Color side_color(core::Side side);
// D-065: the unit's own shade of its side colour (side_color when its side has one unit).
[[nodiscard]] Color unit_color(const core::GameState& state, core::UnitId id);

// D-190 part 38: a unit being placed by hand, for the board's drawing: the part of the battlefield it may stand in, lit in
// its side's colour as a deployment zone is (an arrival from reserves, arrival_area), and where its bases are, which the
// labels keep clear of.
struct PlacingView {
    core::Side side = core::Side::A;
    std::vector<core::Rect> lit;
    std::vector<core::BasePose> bases;
};

// Draws the battlefield (grid, deployment zones) and every model. Read-only. Units for which `dimmed`
// returns true are drawn grey: they can't be clicked now. `emphasised`: the clickable unit under the cursor,
// whose models get a bold outline (D-029). `ui_scale` scales that outline. `model_dimmed` greys single
// models of other units too (D-051: models that can't be picked as the next casualty).
// M76 (D-082 part 2): `highlighted_zone`, the deployment zone of the side setting a unit up by hand (D-081), is shaded
// more strongly and outlined in its side's colour; the other zone is drawn as before.
// Look A part 6 (D-190): `visible`, the part of the window the board shows through (between the columns, under the top
// bar): the labels and tags stay inside it where they can. `named_areas`: the terrain areas whose names are written
// (indices of GameState::terrain, named_terrain_areas), none otherwise. `unit_words`: units whose tag says their name and
// these words (the firing plan's "3 Havoc lascannon", D-190 part 29).
void draw_board(const core::GameState& state, const BoardCamera& camera,
                const std::function<bool(core::UnitId)>& dimmed = {},
                std::optional<core::UnitId> emphasised = std::nullopt, float ui_scale = 1.0f,
                const std::function<bool(core::UnitId, core::ModelId)>& model_dimmed = {},
                std::optional<core::Side> highlighted_zone = std::nullopt,
                std::optional<Rectangle> visible = std::nullopt,
                const std::vector<std::size_t>& named_areas = {},
                const std::vector<std::pair<core::UnitId, std::string>>& unit_words = {},
                const PlacingView& placing = {});

// M76 (D-082 part 2): a unit being placed by hand, drawn as a ghost: each base translucent in the unit's shade, a base
// that makes the placement illegal (core's reasons name it) tinted and outlined red, an emphasised one (under the
// cursor) outlined bold, and the unit's number at their centre as on a placed unit (D-065).
struct GhostBase {
    core::BasePose pose;
    bool at_fault = false;
    bool emphasised = false;
};
void draw_ghost_unit(const BoardCamera& camera, const std::vector<GhostBase>& bases, Color tint, const std::string& label,
                     float ui_scale);

// D-074 part 3 (M66): a base drawn at its pose (an oval at its facing; a round base as a circle). `grow_px` moves the
// outline out from the base's edge (a selection ring round it).
void fill_base(const BoardCamera& camera, const core::BasePose& pose, Color colour, float grow_px = 0.0f);
void draw_base_outline(const BoardCamera& camera, const core::BasePose& pose, float grow_px, float thick_px,
                       Color colour);
// The cross over a base that marks it for removal (along an oval's axes, turned with it).
void draw_base_cross(const BoardCamera& camera, const core::BasePose& pose, float thick_px, Color colour);
// A dashed line on the screen.
void draw_dashed(Vector2 a, Vector2 b, float thick_px, float dash_px, float gap_px, Color colour);
// A closed polyline of world points (an outline), `thick_px` wide.
void draw_world_loop(const BoardCamera& camera, const std::vector<core::Position>& points, float thick_px, Color colour);

// The model whose base is under `screen` (for tooltips), if any. D-074 part 3: inside the base at its facing.
struct HoveredModel {
    const core::Unit* unit = nullptr;
    const core::Model* model = nullptr;
};
[[nodiscard]] std::optional<HoveredModel> model_at(const core::GameState& state, const BoardCamera& camera,
                                                   Vector2 screen);

}  // namespace wh40k::client
