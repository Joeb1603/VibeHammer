#pragma once

// M129 (D-131): the terrain editor's document: a layout file ("kind": "vibehammer-layout", D-128) being edited. Its
// objectives, terrain areas and terrain features are shapes in inches (rectangles at any angle, convex polygons,
// circles) that are picked, moved, turned, resized, added, removed and mirrored (the mission pack's layouts are
// symmetric about the battlefield's centre), then saved as the file. Every key the editor does not edit is kept as it
// was. The problems are core's (layout_preview_state): the editor holds no rules. No raylib, no ImGui.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/data/scenario_loader.hpp"
#include "core/state/game_state.hpp"
#include "core/state/terrain.hpp"

namespace wh40k::client {

// A point in inches: x east from the west edge, y north from the south edge (as the files).
struct PointIn {
    float x = 0.0f;
    float y = 0.0f;
    friend bool operator==(const PointIn&, const PointIn&) = default;
};

enum class LayoutItemKind : std::uint8_t { Objective, Area, Feature };

// An item of the document: an objective, a terrain area (one not linked to an objective: a linked area is its
// objective's shape) or a feature of an area.
struct LayoutItemRef {
    LayoutItemKind kind = LayoutItemKind::Area;
    std::size_t index = 0;    // the objective's or the area's index in the file
    std::size_t feature = 0;  // the feature's index in its area (Feature only)
    friend bool operator==(const LayoutItemRef&, const LayoutItemRef&) = default;
};

// An item's shape in inches: a convex polygon (counter-clockwise) or a circle (an objective marker is the 40 mm marker's
// circle, with `marker`; the range round it is the rules').
struct EditorShape {
    std::vector<PointIn> polygon;  // empty for a circle
    PointIn centre;                // a circle's centre
    float diameter = 0.0f;         // a circle's diameter
    bool marker = false;           // 14.01.01: an objective marker
    [[nodiscard]] bool is_circle() const noexcept { return polygon.empty(); }
};

// A rectangle at an angle: its centre, its width along the turned x axis, its depth along the turned y axis, and the
// turn (degrees, counter-clockwise, in [0, 180)).
struct RectIn {
    PointIn centre;
    float width = 0.0f;
    float depth = 0.0f;
    float angle_deg = 0.0f;
    friend bool operator==(const RectIn&, const RectIn&) = default;
};

// The rectangle's corners, counter-clockwise from the turned (-w/2, -d/2) corner.
[[nodiscard]] std::array<PointIn, 4> rect_corners(const RectIn& r);
// The polygon as a rectangle, when it is one: four corners with right angles (within 0.5 degrees).
[[nodiscard]] std::optional<RectIn> as_rect(const std::vector<PointIn>& polygon);
// The rectangle with corner `corner` (rect_corners' order) dragged to `to`: the opposite corner stays, the angle too;
// width and depth at least `min_size`.
[[nodiscard]] RectIn drag_rect_corner(const RectIn& r, std::size_t corner, PointIn to, float min_size = 0.1f);
// The vertex mean of a polygon, a circle's centre.
[[nodiscard]] PointIn shape_centre(const EditorShape& s);
// `p` turned 180 degrees about the centre of a battlefield `width` by `depth` (inches).
[[nodiscard]] PointIn mirrored(PointIn p, float width, float depth);
// `v` to the nearest multiple of `step` (unchanged when step <= 0).
[[nodiscard]] float snap_to(float v, float step);
// Whether `p` is inside the shape (on the edge counts).
[[nodiscard]] bool shape_contains(const EditorShape& s, PointIn p);

class LayoutEditor {
public:
    // `files` resolves the layout's deployment map file and is what core reads for the problems. The JSON need not be a
    // valid layout: problem() says what is wrong; only the shapes the editor can read are items.
    LayoutEditor(nlohmann::ordered_json layout, core::JsonFileResolver files);
    // A new layout on a deployment map file, with no objectives and no terrain.
    [[nodiscard]] static LayoutEditor blank(std::string name, std::string deployment_map, core::JsonFileResolver files);

    [[nodiscard]] const nlohmann::ordered_json& json() const noexcept { return doc_; }
    // The file's text: two-space indented JSON, numbers at most 2 decimals, ending in a newline.
    [[nodiscard]] std::string save_text() const;

    // The battlefield's size (inches), from the deployment map (44 x 60 until it can be read).
    [[nodiscard]] float width_in() const noexcept { return width_in_; }
    [[nodiscard]] float depth_in() const noexcept { return depth_in_; }

    // Every item, in drawing order: areas, objectives, then features.
    [[nodiscard]] std::vector<LayoutItemRef> items() const;
    // "Area 'Ruin 1'", "Objective 'Centre' (central)", "Feature 'Wall 2' (dense, 5\") in 'Ruin 1'".
    [[nodiscard]] std::string label(LayoutItemRef ref) const;
    [[nodiscard]] std::string name(LayoutItemRef ref) const;
    [[nodiscard]] std::optional<EditorShape> shape(LayoutItemRef ref) const;
    // The topmost item under `p`: a feature, then an objective, then an area.
    [[nodiscard]] std::optional<LayoutItemRef> pick(PointIn p) const;

    // ---- Edits: each one can be undone ----
    // Moves the item; an area or an objective carries its features (an objective, its linked areas' features).
    void move(LayoutItemRef ref, PointIn delta);
    // Turns the item about its centre (its features with it, as move).
    void rotate(LayoutItemRef ref, float degrees);
    // Makes the item's shape this rectangle (its features carried by the centre's move and the turn's change).
    void set_rect(LayoutItemRef ref, const RectIn& r);
    // Moves a polygon's vertex `k` (a rectangle stops being one).
    void move_vertex(LayoutItemRef ref, std::size_t k, PointIn to);
    // Adds a rectangular area, a feature in an area (or in an objective's linked area, made if needed) and an
    // objective with a rectangle of its own and a linked area; each named "<prefix> <n>", the first n unused. Only a
    // dense feature gets its height (D-087); a feature turned dense gets 5" if it has none, one turned otherwise loses it.
    LayoutItemRef add_area(const RectIn& r);
    std::optional<LayoutItemRef> add_feature(LayoutItemRef owner, const RectIn& r, core::TerrainCategory category,
                                             float height_in);
    LayoutItemRef add_objective(core::ObjectiveKind kind, const RectIn& r);
    // Removes the item (an objective with its linked areas and their features; an area with its features).
    void remove(LayoutItemRef ref);
    // A copy turned 180 degrees about the battlefield's centre ("<name> (mirror)"), with its features; nullopt for a
    // feature whose area has no mirror copy to hold it (a feature is mirrored with its area).
    std::optional<LayoutItemRef> mirror_copy(LayoutItemRef ref);
    void set_name(LayoutItemRef ref, const std::string& name);  // an objective's linked areas follow it
    void set_kind(LayoutItemRef ref, core::ObjectiveKind kind);
    void set_category(LayoutItemRef ref, core::TerrainCategory category);
    void set_height(LayoutItemRef ref, float height_in);
    void set_deployment_map(const std::string& path);
    [[nodiscard]] bool can_undo() const noexcept { return !undo_.empty(); }
    bool undo();

    [[nodiscard]] std::optional<core::ObjectiveKind> kind(LayoutItemRef ref) const;
    [[nodiscard]] std::optional<core::TerrainCategory> category(LayoutItemRef ref) const;
    [[nodiscard]] std::optional<float> height(LayoutItemRef ref) const;

    // core's verdict on the document (layout_preview_state): nullopt when it builds, else the first problem.
    [[nodiscard]] const std::optional<std::string>& problem() const noexcept { return problem_; }
    // The last document that built: its map's zones, the objectives and the terrain (nullopt until one has).
    [[nodiscard]] const std::optional<core::GameState>& preview() const noexcept { return preview_; }

private:
    void edit();      // records the document for undo
    void changed();   // after each edit: rounds, re-reads the size, re-checks
    [[nodiscard]] nlohmann::ordered_json* item_json(LayoutItemRef ref);
    [[nodiscard]] const nlohmann::ordered_json* item_json(LayoutItemRef ref) const;
    [[nodiscard]] std::vector<std::size_t> linked_areas(const std::string& objective) const;
    void transform_item(LayoutItemRef ref, PointIn about, float degrees, PointIn delta, bool carry);
    [[nodiscard]] std::string unused_name(const std::string& prefix) const;

    nlohmann::ordered_json doc_;
    core::JsonFileResolver files_;
    std::vector<nlohmann::ordered_json> undo_;
    float width_in_ = 44.0f;
    float depth_in_ = 60.0f;
    std::optional<std::string> problem_;
    std::optional<core::GameState> preview_;
};

}  // namespace wh40k::client
