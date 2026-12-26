#include "board_view.hpp"

#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "army_rules_view.hpp"
#include "base_shape.hpp"
#include "battlefield_view.hpp"
#include "board_font.hpp"
#include "core/geometry/units.hpp"
#include "core/state/queries.hpp"
#include "mission_view.hpp"
#include "unit_status.hpp"
#include "phase_track.hpp"
#include "terrain_view.hpp"

namespace wh40k::client {

namespace {

const Color kBoardFill{46, 58, 48, 255};
const Color kMinorGrid{70, 84, 72, 255};
const Color kMajorGrid{120, 138, 122, 255};
const Color kEdge{200, 210, 200, 255};

void draw_grid(const core::Battlefield& field, const BoardCamera& cam) {
    // 1" minor lines, 6" major lines.
    const int columns = static_cast<int>(std::lround(core::mm_to_inches(field.width_mm)));
    const int rows = static_cast<int>(std::lround(core::mm_to_inches(field.depth_mm)));
    for (int i = 0; i <= columns; ++i) {
        const float x = core::inches_to_mm(static_cast<float>(i));
        const bool major = i % 6 == 0;
        DrawLineEx(cam.to_screen(x, 0.0f), cam.to_screen(x, field.depth_mm), major ? 2.0f : 1.0f,
                   major ? kMajorGrid : kMinorGrid);
    }
    for (int i = 0; i <= rows; ++i) {
        const float y = core::inches_to_mm(static_cast<float>(i));
        const bool major = i % 6 == 0;
        DrawLineEx(cam.to_screen(0.0f, y), cam.to_screen(field.width_mm, y), major ? 2.0f : 1.0f,
                   major ? kMajorGrid : kMinorGrid);
    }
}

const Color kGrey{55, 55, 60, 255};

Color mix(Color a, Color b, float t) {
    auto channel = [t](unsigned char x, unsigned char y) {
        return static_cast<unsigned char>(static_cast<float>(x) + (static_cast<float>(y) - static_cast<float>(x)) * t);
    };
    return Color{channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a)};
}

// D-075: past W 6, a bar filled to the wounds left with "7/12" under it, across the base's lower half (the unit's
// number sits at the centre, D-065).
void draw_wound_bar(const WoundDisplay& w, Vector2 c, float half_width_px) {
    const float width = std::max(18.0f, half_width_px * 1.5f);
    const float height = std::clamp(half_width_px * 0.18f, 4.0f, 10.0f);
    const float below = std::max(8.0f, half_width_px * 0.45f);
    const Rectangle back{c.x - width * 0.5f, c.y + below - height * 0.5f, width, height};
    DrawRectangleRec(Rectangle{back.x - 1.0f, back.y - 1.0f, back.width + 2.0f, back.height + 2.0f}, BLACK);
    DrawRectangleRec(back, Color{60, 20, 20, 255});
    DrawRectangleRec(Rectangle{back.x, back.y, back.width * w.fraction(), back.height}, Color{120, 230, 120, 255});
    const int size = 10 * std::max(1, static_cast<int>(std::lround(std::clamp(half_width_px * 0.4f, 10.0f, 30.0f) / 10.0f)));
    const int tw = board_text_width(w.text.c_str(), size);
    const int tx = static_cast<int>(std::lround(c.x)) - tw / 2;
    const int ty = static_cast<int>(std::lround(back.y + back.height)) + 2;
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dy = -1; dy <= 1; ++dy) {
            if (dx != 0 || dy != 0) board_text(w.text.c_str(), tx + dx, ty + dy, size, BLACK);
        }
    }
    board_text(w.text.c_str(), tx, ty, size, RAYWHITE);
}

void draw_model(const core::Model& model, Color tint, const BoardCamera& cam, bool dimmed, float bold_px) {
    // base.diameter_mm (an oval's width) and length_mm are the true size, drawn to scale (D-074 part 3: an oval at its
    // facing).
    const Vector2 c = cam.to_screen(model.position);
    const float r = cam.to_px(model.base.diameter_mm * 0.5f);
    const Color fill = dimmed ? mix(tint, kGrey, 0.8f) : tint;
    if (model.base.shape == core::BaseShape::Round) {
        DrawCircleV(c, r, fill);
        if (bold_px > 0.0f) {
            DrawRing(c, std::max(0.0f, r - bold_px), r, 0.0f, 360.0f, 48, RAYWHITE);
        } else {
            DrawCircleLinesV(c, r, dimmed ? Color{95, 95, 100, 255} : RAYWHITE);
        }
    } else {
        const core::BasePose pose = core::pose_of(model);
        fill_base(cam, pose, fill);
        if (bold_px > 0.0f) {
            draw_base_outline(cam, pose, -0.5f * bold_px, bold_px, RAYWHITE);
        } else {
            draw_base_outline(cam, pose, 0.0f, 1.0f, dimmed ? Color{95, 95, 100, 255} : RAYWHITE);
        }
    }

    // D-028: a damaged model shows one pip per wound, filled for the wounds it has left. Models at full
    // wounds show nothing (the tooltip gives the numbers). D-075: past W 6, a bar and a number.
    const WoundDisplay w = wound_display(model.wounds_remaining, model.characteristics.wounds);
    if (w.kind == WoundDisplay::Kind::Bar) {
        draw_wound_bar(w, c, r);
    } else if (w.kind == WoundDisplay::Kind::Pips) {
        const int shown = w.total;
        const float pip = std::max(3.0f, r * 0.24f);
        const float step = pip * 2.4f;
        const float x0 = c.x - step * static_cast<float>(shown - 1) * 0.5f;
        for (int i = 0; i < shown; ++i) {
            const Vector2 p{x0 + step * static_cast<float>(i), c.y};
            if (i < model.wounds_remaining) {
                DrawCircleV(p, pip, RAYWHITE);
            } else {
                DrawCircleLinesV(p, pip, RAYWHITE);
            }
        }
    }
}

// D-065: a unit's number at `c`, outlined in black so it reads on any shade. It scales with the bases (`radius_px`, the
// largest base's radius on screen, so with the zoom) within limits set by the UI scale, and is left out when the bases
// are too small on screen for a number to read.
void draw_label(Vector2 c, float radius_px, const std::string& label, bool dimmed, float ui_scale) {
    if (label.empty()) return;
    if (radius_px < 4.0f) return;  // zoomed far out: a number would be a smudge
    // raylib's default font is a 10 px bitmap: whole multiples of 10 stay crisp.
    const float wanted = std::clamp(radius_px * 1.6f, 16.0f * ui_scale, 30.0f * ui_scale);
    const int size = 10 * std::max(1, static_cast<int>(std::lround(wanted / 10.0f)));
    const int w = board_text_width(label.c_str(), size);
    const int tx = static_cast<int>(std::lround(c.x)) - w / 2;
    const int ty = static_cast<int>(std::lround(c.y)) - size / 2;
    const int o = std::max(1, size / 10);
    for (int dx = -o; dx <= o; dx += o) {
        for (int dy = -o; dy <= o; dy += o) {
            if (dx != 0 || dy != 0) board_text(label.c_str(), tx + dx, ty + dy, size, BLACK);
        }
    }
    board_text(label.c_str(), tx, ty, size, dimmed ? Color{185, 185, 190, 255} : RAYWHITE);
}

// Look A (D-190): a unit in combat (03.04) says so under its number, in the rust of a fight, so it can be told at a
// glance from one standing just out of Engagement Range (Joe's playtest of 2026-12-22).
void draw_in_combat_tag(const core::GameState& state, const core::Unit& unit, const BoardCamera& cam, float ui_scale) {
    if (unit.models.empty() || !core::is_engaged(state, unit)) return;
    float x = 0.0f;
    float y = 0.0f;
    float radius_mm = 0.0f;
    for (const core::Model& m : unit.models) {
        x += m.position.x;
        y += m.position.y;
        radius_mm = std::max(radius_mm, m.base.diameter_mm * 0.5f);
    }
    const float n = static_cast<float>(unit.models.size());
    const Vector2 c = cam.to_screen(x / n, y / n);
    const float r = cam.to_px(radius_mm);
    if (r < 4.0f) return;  // zoomed far out, as the number
    const char* text = "IN COMBAT";
    const int size = static_cast<int>(std::lround(11.0f * ui_scale));
    const int w = board_text_width(text, size);
    const int pad = static_cast<int>(std::lround(3.0f * ui_scale));
    const int tx = static_cast<int>(std::lround(c.x)) - w / 2;
    const int ty = static_cast<int>(std::lround(c.y + std::clamp(r * 0.8f, 10.0f * ui_scale, 18.0f * ui_scale)));
    DrawRectangle(tx - pad, ty - 1, w + 2 * pad, size + 2, Color{208, 88, 60, 235});
    board_text(text, tx, ty, size, Color{17, 18, 20, 255});
}

// D-065: the unit's per-side number at the centre of its models.
void draw_unit_label(const core::Unit& unit, const std::string& label, const BoardCamera& cam, bool dimmed,
                     float ui_scale) {
    if (label.empty() || unit.models.empty()) return;
    float x = 0.0f;
    float y = 0.0f;
    float radius_mm = 0.0f;
    for (const core::Model& m : unit.models) {
        x += m.position.x;
        y += m.position.y;
        radius_mm = std::max(radius_mm, m.base.diameter_mm * 0.5f);
    }
    const float n = static_cast<float>(unit.models.size());
    draw_label(cam.to_screen(x / n, y / n), cam.to_px(radius_mm), label, dimmed, ui_scale);
}

void fill_terrain_shape(const BoardCamera& cam, const core::TerrainShape& shape, Color colour);  // below (M88)

// M133 (D-135): the cards' operation markers and tags, stacked under the middle of their objective, terrain area or
// unit: a marker as a diamond in its owner's colour (with the count when there are several), a tag as a small label
// on a dark plate edged in its owner's colour. Hover the place for the details (mission_tooltip, the unit's hover box).
void draw_mission_marks(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    const std::vector<MissionMark> marks = mission_marks(state);
    const int size = 10 * std::max(1, static_cast<int>(std::lround(1.2f * ui_scale)));
    const float line = static_cast<float>(size) + 6.0f * ui_scale;
    std::vector<std::pair<core::MissionSubject, int>> stacked;  // marks drawn per subject so far
    for (const MissionMark& m : marks) {
        int k = 0;
        const auto it = std::find_if(stacked.begin(), stacked.end(), [&m](const auto& p) { return p.first == m.subject; });
        if (it == stacked.end()) {
            stacked.emplace_back(m.subject, 1);
        } else {
            k = it->second++;
        }
        const Vector2 c = cam.to_screen(m.at);
        // D-282: above the subject's centre, stacking upwards: an objective's name is drawn below its centre, and a
        // marker drawn there covered it ("Cen[marker] 0 / 0").
        const float y = c.y - line * (1.0f + static_cast<float>(k));
        const Color owner = m.owner ? side_color(*m.owner) : Color{200, 200, 205, 255};
        if (m.marker) {
            const float r = 7.0f * ui_scale;
            const Vector2 top{c.x - 20.0f * ui_scale, y - r};
            const Vector2 left{top.x - r, y};
            const Vector2 bottom{top.x, y + r};
            const Vector2 right{top.x + r, y};
            DrawTriangle(top, left, bottom, owner);
            DrawTriangle(top, bottom, right, owner);
            DrawLineV(top, left, BLACK);
            DrawLineV(left, bottom, BLACK);
            DrawLineV(bottom, right, BLACK);
            DrawLineV(right, top, BLACK);
        }
        const std::string text = m.marker ? (m.count > 1 ? std::to_string(m.count) + " markers" : std::string("marker"))
                                          : m.text;
        const int w = board_text_width(text.c_str(), size);
        const float x = m.marker ? c.x - 10.0f * ui_scale : c.x - static_cast<float>(w) * 0.5f;
        const Rectangle plate{x - 3.0f * ui_scale, y - static_cast<float>(size) * 0.5f - 2.0f * ui_scale,
                              static_cast<float>(w) + 6.0f * ui_scale, static_cast<float>(size) + 4.0f * ui_scale};
        DrawRectangleRec(plate, Color{20, 20, 24, 200});
        DrawRectangleLinesEx(plate, 1.5f * ui_scale, owner);
        board_text(text.c_str(), static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)) - size / 2, size,
                 RAYWHITE);
    }
}

// M168b (D-175): the markers rules placed (Surprise Assault's Tunnel Markers): each footprint filled in its player's
// colour, outlined, with its name below. Drawn under the bases.
void draw_rule_markers(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    const int size = 10 * std::max(1, static_cast<int>(std::lround(1.2f * ui_scale)));
    for (const RuleMarkerView& m : rule_marker_views(state)) {
        const Vector2 c = cam.to_screen(m.at);
        const float r = cam.to_px(m.radius_mm);
        const Color tint = side_color(m.side);
        DrawCircleV(c, r, ColorAlpha(tint, 0.55f));
        DrawRing(c, std::max(0.0f, r - 2.0f * ui_scale), r, 0.0f, 360.0f, 48, BLACK);
        const int w = board_text_width(m.label.c_str(), size);
        board_text(m.label.c_str(), static_cast<int>(std::lround(c.x - 0.5f * static_cast<float>(w))),
                 static_cast<int>(std::lround(c.y + r + 3.0f * ui_scale)), size, RAYWHITE);
    }
}

// D-181 (item 20): the centre of the battlefield, a small cross with a dot; and, when an active mission card counts
// units within (or not within) X" of it, a dashed circle of each such X with its distance.
void draw_centre(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    const CentreMarks marks = centre_marks(state);
    const Vector2 c = cam.to_screen(marks.centre);
    const float arm = 9.0f * ui_scale;
    const Color colour{235, 235, 240, 200};
    DrawLineEx(Vector2{c.x - arm, c.y}, Vector2{c.x + arm, c.y}, 2.0f * ui_scale, colour);
    DrawLineEx(Vector2{c.x, c.y - arm}, Vector2{c.x, c.y + arm}, 2.0f * ui_scale, colour);
    DrawCircleV(c, 2.5f * ui_scale, colour);
    const int size = 10 * std::max(1, static_cast<int>(std::lround(1.2f * ui_scale)));
    for (const float mm : marks.radii_mm) {
        const float r = cam.to_px(mm);
        constexpr int kDashes = 48;
        for (int i = 0; i < kDashes; i += 2) {
            const float a0 = 360.0f * static_cast<float>(i) / kDashes;
            DrawRing(c, std::max(0.0f, r - 1.5f * ui_scale), r, a0, a0 + 360.0f / kDashes, 4, Color{255, 225, 120, 200});
        }
        const std::string text = std::to_string(static_cast<int>(std::lround(mm / core::MM_PER_INCH))) + "\" of centre";
        board_text(text.c_str(), static_cast<int>(std::lround(c.x + r * 0.71f + 4.0f * ui_scale)),
                 static_cast<int>(std::lround(c.y - r * 0.71f)) - size, size, Color{255, 225, 120, 230});
    }
}

// D-084 (M86): the objective areas, filled with their controller's colour (neutral grey while neither player controls
// one), outlined, with their name and VP just above the area (where the models standing in it don't hide it). Drawn
// under the grid, the bases and their labels.
// D-281: drawn twice, the areas under the terrain features and then (`labels`) the kind's letter and the name over them:
// the ruins' walls were drawn across the names ("West expans on").
void draw_objectives(const core::GameState& state, const BoardCamera& cam, float ui_scale, bool labels) {
    for (const ObjectiveMark& m : objective_marks(state)) {
        const Vector2 c = cam.to_screen(m.centre);
        const float r = cam.to_px(m.radius_mm);
        const Color tint = m.controller ? side_color(*m.controller) : Color{200, 200, 205, 255};
        const float thick = (m.secured ? 4.0f : 2.0f) * ui_scale;
        float below_centre = 0.0f;  // Look A (D-190): the label goes inside the area, under its marker
        if (!labels && m.shape) {
            // M129 (D-131): a terrain objective: its polygon.
            fill_terrain_shape(cam, *m.shape, ColorAlpha(tint, m.controller ? 0.32f : 0.14f));
            draw_world_loop(cam, m.shape->vertices, thick, ColorAlpha(tint, 0.9f));
        } else if (!labels) {
            DrawCircleV(c, r, ColorAlpha(tint, m.controller ? 0.32f : 0.14f));
            DrawRing(c, std::max(0.0f, r - thick), r, 0.0f, 360.0f, 96, ColorAlpha(tint, 0.9f));
        }
        if (m.marker_radius_mm > 0.0f) {  // M93 (D-094): the 40 mm marker itself, inside its 3" range
            const float mr = cam.to_px(m.marker_radius_mm);
            below_centre = std::max(below_centre, mr);
            if (!labels) {
                DrawCircleV(c, mr, ColorAlpha(tint, 0.85f));
                DrawRing(c, std::max(0.0f, mr - 1.5f * ui_scale), mr, 0.0f, 360.0f, 48, BLACK);
            }
        }
        if (m.kind != core::ObjectiveKind::Unspecified) {
            // M118 (D-120): the objective's kind as a letter in its middle (H home, C central, E expansion); a home
            // objective ringed in its owner's colour.
            const char* letter = m.kind == core::ObjectiveKind::Home      ? "H"
                                 : m.kind == core::ObjectiveKind::Central ? "C"
                                                                          : "E";
            const float ir = cam.to_px(m.marker_radius_mm > 0.0f ? m.marker_radius_mm : 20.0f);
            below_centre = std::max(below_centre, ir);
            if (m.home_of) {
                if (!labels) {
                    DrawRing(c, ir + 1.0f * ui_scale, ir + 4.0f * ui_scale, 0.0f, 360.0f, 48, side_color(*m.home_of));
                }
                below_centre = std::max(below_centre, ir + 4.0f * ui_scale);
            }
            const int ls = 10 * std::max(1, static_cast<int>(std::lround(1.4f * ui_scale)));
            const int lw = board_text_width(letter, ls);
            if (labels) board_text(letter, static_cast<int>(std::lround(c.x)) - lw / 2, static_cast<int>(std::lround(c.y)) - ls / 2,
                     ls, BLACK);
        }
        if (m.consolidating && !labels) {  // M90 (D-091): the Objective Consolidation's area, outlined in gold
            if (m.shape) {
                draw_world_loop(cam, m.shape->vertices, thick + 3.0f * ui_scale, Color{240, 200, 60, 230});
            } else {
                DrawRing(c, r, r + 3.0f * ui_scale, 0.0f, 360.0f, 96, Color{240, 200, 60, 230});
            }
        }
        // Look A (D-190): the name inside the objective's own area, under its marker, so two areas close together never
        // carry each other's names (Joe's playtest: South centre's name was drawn over North centre). The text shrinks
        // to the area's width, and is left out when the area is too small on screen to hold it.
        if (!labels) continue;
        int size = static_cast<int>(std::lround(15.0f * ui_scale));
        const float room = 2.0f * r * 0.9f;
        while (size > 9 && static_cast<float>(board_text_width(m.label.c_str(), size)) > room) --size;
        const int w = board_text_width(m.label.c_str(), size);
        if (static_cast<float>(w) <= room || m.shape) {
            const float gap = 3.0f * ui_scale;
            const int tx = static_cast<int>(std::lround(c.x)) - w / 2;
            const int ty = below_centre > 0.0f ? static_cast<int>(std::lround(c.y + below_centre + gap))
                                               : static_cast<int>(std::lround(c.y)) - size / 2;
            DrawRectangle(tx - 3, ty - 1, w + 6, size + 2, ColorAlpha(BLACK, 0.55f));
            board_text(m.label.c_str(), tx, ty, size, RAYWHITE);
        }
    }
}

// M88 (D-087): terrain colours: areas a faint wash with a dashed-looking outline; features filled by category
// (Exposed a dusty brown, Light a light grey, Dense a dark stone grey with a light rim).
const Color kAreaFill{150, 140, 110, 255};
const Color kAreaEdge{205, 195, 160, 255};
const Color kExposedFill{120, 96, 64, 255};
const Color kLightFill{150, 150, 145, 255};
const Color kDenseFill{78, 74, 70, 255};
const Color kDenseEdge{190, 185, 175, 255};

// A convex polygon or a circle (world mm) filled on the screen.
void fill_terrain_shape(const BoardCamera& cam, const core::TerrainShape& shape, Color colour) {
    if (shape.is_circle()) {
        DrawCircleV(cam.to_screen(shape.centre), cam.to_px(shape.diameter_mm * 0.5f), colour);
        return;
    }
    std::vector<Vector2> fan;
    fan.reserve(shape.vertices.size() + 1);
    for (const core::Position& p : shape.vertices) fan.push_back(cam.to_screen(p));
    fan.push_back(fan.front());
    rlDisableBackfaceCulling();  // the screen's y runs down, so the world's counter-clockwise outline turns round
    DrawTriangleFan(fan.data(), static_cast<int>(fan.size()), colour);
    rlEnableBackfaceCulling();
}

void outline_terrain_shape(const BoardCamera& cam, const core::TerrainShape& shape, float thick_px, Color colour) {
    if (shape.is_circle()) {
        const float r = cam.to_px(shape.diameter_mm * 0.5f);
        DrawRing(cam.to_screen(shape.centre), std::max(0.0f, r - 0.5f * thick_px), r + 0.5f * thick_px, 0.0f, 360.0f,
                 96, colour);
        return;
    }
    draw_world_loop(cam, shape.vertices, thick_px, colour);
}

// M88: the terrain areas (a faint wash, outlined; an obscuring area more strongly) under the objectives, and the features
// over them (drawn by draw_terrain_features).
void draw_terrain_areas(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    for (const TerrainMark& m : terrain_marks(state)) {
        if (!m.is_area) continue;
        fill_terrain_shape(cam, m.shape, ColorAlpha(kAreaFill, m.obscuring ? 0.22f : 0.12f));
        outline_terrain_shape(cam, m.shape, 1.5f * ui_scale, ColorAlpha(kAreaEdge, m.obscuring ? 0.75f : 0.45f));
    }
}

void draw_terrain_features(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    for (const TerrainMark& m : terrain_marks(state)) {
        if (m.is_area) continue;
        switch (m.category) {
            case core::TerrainCategory::Exposed:
                fill_terrain_shape(cam, m.shape, ColorAlpha(kExposedFill, 0.55f));
                outline_terrain_shape(cam, m.shape, 1.0f * ui_scale, ColorAlpha(kExposedFill, 0.9f));
                break;
            case core::TerrainCategory::Light:
                fill_terrain_shape(cam, m.shape, kLightFill);
                outline_terrain_shape(cam, m.shape, 1.0f * ui_scale, ColorAlpha(BLACK, 0.6f));
                break;
            case core::TerrainCategory::Dense:
                fill_terrain_shape(cam, m.shape, kDenseFill);
                outline_terrain_shape(cam, m.shape, 1.5f * ui_scale, kDenseEdge);
                break;
        }
    }
    // The areas' names, at the top of each area (objective areas carry the objective's label already).
    const int size = 10 * std::max(1, static_cast<int>(std::lround(1.4f * ui_scale)));
    for (const core::TerrainArea& a : state.terrain) {
        if (a.objective) continue;
        const core::Rect b = core::shape_bounds(a.shape);
        const Vector2 top = cam.to_screen(0.5f * (b.min_x + b.max_x), b.max_y);
        const int w = board_text_width(a.name.c_str(), size);
        const int tx = static_cast<int>(std::lround(top.x)) - w / 2;
        const int ty = static_cast<int>(std::lround(top.y)) + 2;
        board_text(a.name.c_str(), tx + 1, ty + 1, size, ColorAlpha(BLACK, 0.8f));
        board_text(a.name.c_str(), tx, ty, size, ColorAlpha(kAreaEdge, 0.95f));
    }
}

}  // namespace

void fill_base(const BoardCamera& cam, const core::BasePose& pose, Color colour, float grow_px) {
    if (pose.base.shape == core::BaseShape::Round) {
        DrawCircleV(cam.to_screen(pose.position), cam.to_px(pose.base.diameter_mm * 0.5f) + grow_px, colour);
        return;
    }
    const float px = cam.px_per_mm();
    const std::vector<core::Position> pts = offset_outline(pose, px > 0.0f ? grow_px / px : 0.0f, 64);
    std::vector<Vector2> fan;
    fan.reserve(pts.size() + 2);
    fan.push_back(cam.to_screen(pose.position));
    for (const core::Position& p : pts) fan.push_back(cam.to_screen(p));
    fan.push_back(fan[1]);
    rlDisableBackfaceCulling();  // the screen's y runs down, so the world's counter-clockwise outline turns round
    DrawTriangleFan(fan.data(), static_cast<int>(fan.size()), colour);
    rlEnableBackfaceCulling();
}

void draw_world_loop(const BoardCamera& cam, const std::vector<core::Position>& points, float thick_px, Color colour) {
    if (points.size() < 2) return;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const core::Position& a = points[i];
        const core::Position& b = points[(i + 1) % points.size()];
        DrawLineEx(cam.to_screen(a), cam.to_screen(b), thick_px, colour);
    }
}

void draw_base_outline(const BoardCamera& cam, const core::BasePose& pose, float grow_px, float thick_px,
                       Color colour) {
    if (pose.base.shape == core::BaseShape::Round) {
        const float r = cam.to_px(pose.base.diameter_mm * 0.5f) + grow_px;
        if (thick_px <= 1.0f) {
            DrawCircleLinesV(cam.to_screen(pose.position), r, colour);
        } else {
            DrawRing(cam.to_screen(pose.position), std::max(0.0f, r - 0.5f * thick_px), r + 0.5f * thick_px, 0.0f,
                     360.0f, 48, colour);
        }
        return;
    }
    const float px = cam.px_per_mm();
    draw_world_loop(cam, offset_outline(pose, px > 0.0f ? grow_px / px : 0.0f, 72), thick_px, colour);
}

void draw_base_cross(const BoardCamera& cam, const core::BasePose& pose, float thick_px, Color colour) {
    // The cross's arms reach 0.7 of the way to the edge along the diagonals of the base's axes.
    const BaseAxes ax = pose.base.shape == core::BaseShape::Round ? BaseAxes{} : base_axes(pose.facing_deg);
    const float a = 0.35f * (pose.base.shape == core::BaseShape::Round ? pose.base.diameter_mm
                                                                       : std::max(pose.base.length_mm, pose.base.diameter_mm));
    const float b = 0.35f * pose.base.diameter_mm;
    const auto at = [&](float u, float v) {
        return cam.to_screen(pose.position.x + u * static_cast<float>(ax.ux) + v * static_cast<float>(ax.vx),
                             pose.position.y + u * static_cast<float>(ax.uy) + v * static_cast<float>(ax.vy));
    };
    DrawLineEx(at(-a, -b), at(a, b), thick_px, colour);
    DrawLineEx(at(-a, b), at(a, -b), thick_px, colour);
}

Color to_color(Rgb rgb) { return Color{rgb.r, rgb.g, rgb.b, 255}; }

Color side_color(core::Side side) { return to_color(side_rgb(side)); }

Color unit_color(const core::GameState& state, core::UnitId id) { return to_color(unit_tint(state, id)); }

namespace {

// M118 (D-120): a deployment map's zones (each convex piece filled, the outline over them), the territory line dashed,
// and the Attacker's and the Defender's labels just inside their battlefield edges.
void fill_map_zones(const core::GameState& state, const BoardCamera& cam, std::optional<core::Side> highlighted_zone) {
    for (const ZoneView& z : zone_views(state)) {
        // D-185: neutral until the roll-off decides whose zone it is.
        const Color base = z.decided ? side_color(z.side) : Color{200, 200, 190, 255};
        const Color colour = ColorAlpha(base, highlighted_zone == z.side ? 0.34f : 0.18f);
        for (const std::vector<core::Position>& piece : z.fill) {
            std::vector<Vector2> fan;
            fan.reserve(piece.size() + 1);
            for (const core::Position& p : piece) fan.push_back(cam.to_screen(p));
            fan.push_back(fan.front());
            rlDisableBackfaceCulling();  // the screen's y runs down (as fill_terrain_shape)
            DrawTriangleFan(fan.data(), static_cast<int>(fan.size()), colour);
            rlEnableBackfaceCulling();
        }
    }
}

void draw_dashed(Vector2 a, Vector2 b, float thick_px, float dash_px, float gap_px, Color colour) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 0.0f) return;
    for (float t = 0.0f; t < len; t += dash_px + gap_px) {
        const float u = std::min(len, t + dash_px);
        DrawLineEx(Vector2{a.x + dx * t / len, a.y + dy * t / len}, Vector2{a.x + dx * u / len, a.y + dy * u / len},
                   thick_px, colour);
    }
}

void draw_map_lines(const core::GameState& state, const BoardCamera& cam, float ui_scale,
                    std::optional<core::Side> highlighted_zone) {
    for (const ZoneView& z : zone_views(state)) {
        const bool strong = highlighted_zone == z.side;
        const Color colour = ColorAlpha(z.decided ? side_color(z.side) : Color{200, 200, 190, 255}, strong ? 1.0f : 0.8f);
        for (const auto& seg : z.outline) {
            DrawLineEx(cam.to_screen(seg[0]), cam.to_screen(seg[1]), (strong ? 3.0f : 2.0f) * ui_scale, colour);
        }
    }
    if (const auto line = territory_line(state)) {
        draw_dashed(cam.to_screen((*line)[0]), cam.to_screen((*line)[1]), 2.0f * ui_scale, 12.0f * ui_scale,
                    8.0f * ui_scale, Color{235, 235, 225, 200});
    }
}

void draw_role_labels(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    const int size = 10 * std::max(1, static_cast<int>(std::lround(1.6f * ui_scale)));
    const float inset = core::inches_to_mm(0.8f);
    for (const RoleLabel& l : role_labels(state)) {
        core::Position at = l.at;
        switch (l.edge) {
            case core::BattlefieldEdge::North: at.y -= inset; break;
            case core::BattlefieldEdge::South: at.y += inset; break;
            case core::BattlefieldEdge::East: at.x -= inset; break;
            case core::BattlefieldEdge::West: at.x += inset; break;
        }
        const Vector2 c = cam.to_screen(at);
        const int w = board_text_width(l.text.c_str(), size);
        int tx = static_cast<int>(std::lround(c.x)) - w / 2;
        if (l.edge == core::BattlefieldEdge::West) tx = static_cast<int>(std::lround(c.x));
        if (l.edge == core::BattlefieldEdge::East) tx = static_cast<int>(std::lround(c.x)) - w;
        const int ty = static_cast<int>(std::lround(c.y)) - size / 2;
        // D-281: on a plate, as the objectives' labels, so a side's colour reads over its own zone's fill.
        DrawRectangle(tx - 4, ty - 2, w + 8, size + 4, ColorAlpha(BLACK, 0.6f));
        const Color ink = l.decided ? ColorBrightness(side_color(l.side), 0.45f) : Color{225, 225, 215, 255};
        board_text(l.text.c_str(), tx, ty, size, ink);
    }
}

}  // namespace

void draw_busy_unit(const core::GameState& state, const BoardCamera& cam, float ui_scale);  // below (D-190)

void draw_board(const core::GameState& state, const BoardCamera& cam,
                const std::function<bool(core::UnitId)>& dimmed, std::optional<core::UnitId> emphasised,
                float ui_scale, const std::function<bool(core::UnitId, core::ModelId)>& model_dimmed,
                std::optional<core::Side> highlighted_zone) {
    const core::Rect board{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm};
    DrawRectangleRec(cam.to_screen(board), kBoardFill);
    if (state.deployment_map) {
        fill_map_zones(state, cam, highlighted_zone);  // M118 (D-120)
    } else {
        for (const core::Side side : {core::Side::A, core::Side::B}) {
            const core::Rect zone = core::zone_rect(state.battlefield, state.side(side).deployment_zone.value());
            // M76: the zone a side is setting a unit up in, more strongly (D-082 part 2).
            DrawRectangleRec(cam.to_screen(zone),
                             ColorAlpha(side_color(side), highlighted_zone == side ? 0.34f : 0.18f));
        }
    }
    draw_terrain_areas(state, cam, ui_scale);  // M88 (D-087)
    draw_objectives(state, cam, ui_scale, false);  // D-084 (M86)
    draw_grid(state.battlefield, cam);
    draw_centre(state, cam, ui_scale);            // D-181 (item 20)
    draw_terrain_features(state, cam, ui_scale);  // M88: over the grid, under the bases
    draw_objectives(state, cam, ui_scale, true);  // D-281: the names over the walls
    draw_rule_markers(state, cam, ui_scale);      // M168b (D-175): under the bases
    DrawRectangleLinesEx(cam.to_screen(board), 2.0f, kEdge);
    if (state.deployment_map) {
        draw_map_lines(state, cam, ui_scale, highlighted_zone);  // M118 (D-120)
        draw_role_labels(state, cam, ui_scale);
    } else if (highlighted_zone) {
        const core::Rect zone =
            core::zone_rect(state.battlefield, state.side(*highlighted_zone).deployment_zone.value());
        DrawRectangleLinesEx(cam.to_screen(zone), 3.0f * ui_scale, side_color(*highlighted_zone));
    }

    for (const core::Unit& unit : state.units) {
        const bool grey = dimmed && dimmed(unit.id);
        const Color tint = unit_color(state, unit.id);  // D-065
        for (const core::Model& model : unit.models) {
            const bool model_grey = grey || (model_dimmed && model_dimmed(unit.id, model.id));
            draw_model(model, tint, cam, model_grey, emphasised == unit.id && !model_grey ? 3.0f * ui_scale : 0.0f);
        }
    }
    draw_busy_unit(state, cam, ui_scale);         // Look A (D-190)
    for (const core::Unit& unit : state.units) {  // labels on top of every base
        if (const auto style = unit_style(state, unit.id)) {
            draw_unit_label(unit, style->label, cam, dimmed && dimmed(unit.id), ui_scale);
            draw_in_combat_tag(state, unit, cam, ui_scale);
        }
    }
    draw_mission_marks(state, cam, ui_scale);  // M133 (D-135): over everything
}

// Look A (D-190): the unit the game is busy with (either side's: Joe's ask, to see which unit the enemy selected), each
// base ringed in amber and "Moving", "Charging", "Shooting" ... above the unit.
void draw_busy_unit(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    const std::optional<BusyUnit> busy = busy_unit(state);
    if (!busy) return;
    const core::Unit* unit = state.find_unit(busy->unit);
    if (unit == nullptr || unit->models.empty()) return;
    const Color amber{227, 166, 60, 255};
    const float ring = 3.0f * ui_scale;
    float top = 1e9f;
    float x = 0.0f;
    for (const core::Model& m : unit->models) {
        const Vector2 c = cam.to_screen(m.position);
        const float r = cam.to_px(m.base.diameter_mm * 0.5f);
        if (m.base.shape == core::BaseShape::Round) {
            DrawRing(c, r + ring * 0.5f, r + ring * 1.5f, 0.0f, 360.0f, 48, amber);
        } else {
            draw_base_outline(cam, core::pose_of(m), ring * 0.5f, ring, amber);
        }
        top = std::min(top, c.y - cam.to_px(std::max(m.base.diameter_mm, m.base.length_mm) * 0.5f));
        x += c.x;
    }
    x /= static_cast<float>(unit->models.size());
    const int size = static_cast<int>(std::lround(14.0f * ui_scale));
    const int w = board_text_width(busy->doing.c_str(), size);
    const int pad = static_cast<int>(std::lround(4.0f * ui_scale));
    const int tx = static_cast<int>(std::lround(x)) - w / 2;
    const int ty = static_cast<int>(std::lround(top - ring * 2.0f)) - size - pad;
    DrawRectangle(tx - pad, ty - pad / 2, w + 2 * pad, size + pad, amber);
    board_text(busy->doing.c_str(), tx, ty, size, Color{17, 18, 20, 255});
}

void draw_ghost_unit(const BoardCamera& cam, const std::vector<GhostBase>& bases, Color tint, const std::string& label,
                     float ui_scale) {
    if (bases.empty()) return;
    const Color fault{230, 60, 60, 255};
    float x = 0.0f;
    float y = 0.0f;
    float radius_mm = 0.0f;
    for (const GhostBase& g : bases) {
        // Translucent, so the board and anything under it show through (a ghost is not on the battlefield yet).
        fill_base(cam, g.pose, g.at_fault ? ColorAlpha(mix(tint, fault, 0.6f), 0.75f) : ColorAlpha(tint, 0.7f));
        x += g.pose.position.x;
        y += g.pose.position.y;
        radius_mm = std::max(radius_mm, g.pose.base.diameter_mm * 0.5f);
    }
    for (const GhostBase& g : bases) {  // outlines over every fill
        if (g.at_fault) {
            draw_base_outline(cam, g.pose, 0.5f * ui_scale, 2.5f * ui_scale, fault);
        } else {
            draw_base_outline(cam, g.pose, 0.0f, g.emphasised ? 2.5f * ui_scale : 1.0f, Color{255, 255, 255, 210});
        }
        if (g.emphasised && g.at_fault) draw_base_outline(cam, g.pose, 2.5f * ui_scale, 1.5f * ui_scale, RAYWHITE);
    }
    const float n = static_cast<float>(bases.size());
    draw_label(cam.to_screen(x / n, y / n), cam.to_px(radius_mm), label, false, ui_scale);
}

std::optional<HoveredModel> model_at(const core::GameState& state, const BoardCamera& cam, Vector2 screen) {
    const core::Position p = cam.to_world(screen);
    for (const core::Unit& unit : state.units) {
        for (const core::Model& model : unit.models) {
            if (base_contains(core::pose_of(model), p)) return HoveredModel{&unit, &model};  // D-074 part 3
        }
    }
    return std::nullopt;
}

}  // namespace wh40k::client
