#include "board_view.hpp"

#include <rlgl.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <optional>
#include <utility>
#include <vector>

#include "army_rules_view.hpp"
#include "base_shape.hpp"
#include "battlefield_view.hpp"
#include "board_font.hpp"
#include "core/geometry/units.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "mission_view.hpp"
#include "unit_status.hpp"
#include "phase_track.hpp"
#include "move_plan.hpp"
#include "terrain_view.hpp"
#include "warhead_view.hpp"

namespace wh40k::client {

namespace {

// Look A (D-190, the mockups as the spec since 2026-12-26): a dark olive table with a faint grid, so the units and the
// labels carry the colour.
const Color kBoardFill{40, 43, 38, 255};
const Color kMinorGrid{48, 52, 46, 255};
const Color kMajorGrid{62, 67, 59, 255};
const Color kEdge{92, 96, 88, 255};
const Color kInk{17, 18, 20, 255};          // theme::kBg
const Color kPlate{24, 25, 28, 235};        // theme::kPanel, a label's plate
const Color kPlateEdge{62, 64, 70, 255};
const Color kBoneText{231, 226, 215, 255};  // theme::kText
const Color kDimText{148, 144, 137, 255};   // theme::kTextDim
const Color kAmberC{227, 166, 60, 255};     // theme::kAmber

std::string upper_ascii(std::string text) {
    for (char& ch : text) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return text;
}

// The screen rectangles the board's labels already hold this frame, so a later label moves clear of them (Joe's
// playtest of 2026-12-26: labels over each other and under units).
class LabelSpace {
public:
    LabelSpace() = default;
    // Codex's review: a label never leaves the board's visible area (under the top bar, behind a column) when another
    // place for it is inside.
    explicit LabelSpace(std::optional<Rectangle> visible) : visible_(visible) {}
    [[nodiscard]] bool inside(const Rectangle& r) const {
        return !visible_ || (r.x >= visible_->x && r.y >= visible_->y && r.x + r.width <= visible_->x + visible_->width &&
                             r.y + r.height <= visible_->y + visible_->height);
    }
    void take(const Rectangle& r) { taken_.push_back(r); }
    // A model's base: a label moves clear of it when it can, and covers it before it covers another label.
    void take_base(const Rectangle& r) {
        taken_.push_back(r);
        bases_.push_back(r);
    }
    // The first of `options` that is clear, taken; else the one inside the visible area that covers least (a label
    // counting ten times a base); else the first.
    Rectangle place(const std::vector<Rectangle>& options) {
        const Rectangle* best = nullptr;
        float least = 0.0f;
        for (const Rectangle& r : options) {
            if (!inside(r)) continue;
            float covered = 0.0f;
            for (const Rectangle& t : taken_) covered += 10.0f * overlap(r, t);
            for (const Rectangle& t : bases_) covered -= 9.0f * overlap(r, t);  // in both lists
            if (best == nullptr || covered < least - 0.5f) {
                best = &r;
                least = covered;
            }
        }
        const Rectangle chosen = best != nullptr ? *best : options.front();
        take(chosen);
        return chosen;
    }

private:
    std::optional<Rectangle> visible_;
    std::vector<Rectangle> taken_;
    std::vector<Rectangle> bases_;

    static float overlap(const Rectangle& a, const Rectangle& b) {
        const float w = std::min(a.x + a.width, b.x + b.width) - std::max(a.x, b.x);
        const float h = std::min(a.y + a.height, b.y + b.height) - std::max(a.y, b.y);
        return w > 0.0f && h > 0.0f ? w * h : 0.0f;
    }
};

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

// Look A: inch ticks just outside the battlefield's edges, every 6" longer (the mockups' ruler).
void draw_edge_ruler(const core::Battlefield& field, const BoardCamera& cam, float ui_scale) {
    const int columns = static_cast<int>(std::lround(core::mm_to_inches(field.width_mm)));
    const int rows = static_cast<int>(std::lround(core::mm_to_inches(field.depth_mm)));
    const float short_px = 3.0f * ui_scale;
    const float long_px = 7.0f * ui_scale;
    const Color tick{78, 82, 76, 255};
    for (int i = 0; i <= columns; ++i) {
        const float x = core::inches_to_mm(static_cast<float>(i));
        const float len = i % 6 == 0 ? long_px : short_px;
        const Vector2 top = cam.to_screen(x, 0.0f);
        const Vector2 bottom = cam.to_screen(x, field.depth_mm);
        const float dir = top.y < bottom.y ? -1.0f : 1.0f;
        DrawLineEx(top, Vector2{top.x, top.y + dir * len}, 1.0f, tick);
        DrawLineEx(bottom, Vector2{bottom.x, bottom.y - dir * len}, 1.0f, tick);
    }
    for (int i = 0; i <= rows; ++i) {
        const float y = core::inches_to_mm(static_cast<float>(i));
        const float len = i % 6 == 0 ? long_px : short_px;
        const Vector2 left = cam.to_screen(0.0f, y);
        const Vector2 right = cam.to_screen(field.width_mm, y);
        const float dir = left.x < right.x ? -1.0f : 1.0f;
        DrawLineEx(left, Vector2{left.x + dir * len, left.y}, 1.0f, tick);
        DrawLineEx(right, Vector2{right.x - dir * len, right.y}, 1.0f, tick);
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
    // Look A: a dark base tinted with its side's colour, ringed in that colour (the mockups: plain blue against rust,
    // no shade per unit); greyed when it can't be clicked now, ringed in amber under the cursor.
    const Color fill = mix(kInk, tint, dimmed ? 0.16f : 0.38f);
    const Color edge = dimmed ? mix(tint, kGrey, 0.45f) : (bold_px > 0.0f ? kAmberC : tint);
    const float ring = std::clamp(r * 0.16f, 1.5f, 3.0f) + bold_px * 0.5f;
    if (model.base.shape == core::BaseShape::Round) {
        DrawCircleV(c, r, fill);
        DrawRing(c, std::max(0.0f, r - ring), r, 0.0f, 360.0f, 48, edge);
        if (!dimmed && r >= 6.0f && model.wounds_remaining >= model.characteristics.wounds) {
            DrawCircleV(c, std::max(1.5f, r * 0.14f), ColorAlpha(tint, 0.9f));
        }
    } else {
        const core::BasePose pose = core::pose_of(model);
        fill_base(cam, pose, fill);
        draw_base_outline(cam, pose, -0.5f * ring, ring, edge);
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

// D-065, look A: the unit's per-side number on a small tag in its side's colour just above its models (the mockups),
// moved below or beside them when another label holds that place; the unit under the cursor also shows its name, and the
// one the game is busy with its name and what it does ("3 Terminators \u00b7 charging", D-190 part 24: one label a unit,
// never a second one piled on it). `doing`: that word, else empty. A unit in combat (03.04) says so with a rust bar
// beside its number (Joe's playtest of 2026-12-22: told at a glance from one just out of Engagement Range).
void draw_unit_tag(const core::Unit& unit, const UnitStyle& style, Color tint, const BoardCamera& cam, bool dimmed,
                   bool named, const std::string& doing, bool in_combat, float ui_scale, LabelSpace& space) {
    if (unit.models.empty() || (style.label.empty() && !named && !in_combat && doing.empty())) return;
    float x = 0.0f;
    float top = 1e9f;
    float bottom = -1e9f;
    float left = 1e9f;
    float right = -1e9f;
    float radius_px = 0.0f;
    for (const core::Model& m : unit.models) {
        const Vector2 c = cam.to_screen(m.position);
        const float r = cam.to_px(std::max(m.base.diameter_mm, m.base.length_mm) * 0.5f);
        radius_px = std::max(radius_px, r);
        x += c.x;
        top = std::min(top, c.y - r);
        bottom = std::max(bottom, c.y + r);
        left = std::min(left, c.x - r);
        right = std::max(right, c.x + r);
    }
    if (radius_px < 3.0f && !named && doing.empty()) return;  // zoomed far out: a tag would cover the unit
    x /= static_cast<float>(unit.models.size());
    const std::string number = style.label;
    std::string name = named || !doing.empty() ? style.display_name : std::string();
    if (!doing.empty()) {
        name += " \u00b7 " + doing;
    } else if (in_combat) {
        name += name.empty() ? "in combat" : " \u00b7 in combat";
    }
    const int size = static_cast<int>(std::lround(13.0f * ui_scale));
    const float pad = 4.0f * ui_scale;
    const float h = static_cast<float>(size) + 2.0f * ui_scale;
    const float num_w = number.empty() ? 0.0f : std::max(h, static_cast<float>(board_text_width(number.c_str(), size)) + 2.0f * pad);
    const float name_w = name.empty() ? 0.0f : static_cast<float>(board_text_width(name.c_str(), size)) + 2.0f * pad;
    const float w = num_w + name_w;
    const float gap = 3.0f * ui_scale;
    const float mid_y = 0.5f * (top + bottom) - 0.5f * h;
    std::vector<Rectangle> options{Rectangle{x - 0.5f * w, top - gap - h, w, h}, Rectangle{x - 0.5f * w, bottom + gap, w, h},
                                   Rectangle{right + gap, mid_y, w, h}, Rectangle{left - gap - w, mid_y, w, h}};
    for (const float ty : {top - gap - h, bottom + gap}) {  // off its corners, then one label further out
        options.push_back(Rectangle{right - 0.5f * w, ty, w, h});
        options.push_back(Rectangle{left - 0.5f * w, ty, w, h});
    }
    options.push_back(Rectangle{x - 0.5f * w, top - 2.0f * (gap + h), w, h});
    options.push_back(Rectangle{x - 0.5f * w, bottom + 2.0f * gap + h, w, h});
    const Rectangle r = space.place(options);
    const Color fill = dimmed ? mix(tint, kGrey, 0.35f) : tint;
    if (num_w > 0.0f) {
        DrawRectangleRec(Rectangle{r.x, r.y, num_w, h}, fill);
        const int tw = board_text_width(number.c_str(), size);
        board_text(number.c_str(), static_cast<int>(std::lround(r.x + 0.5f * (num_w - static_cast<float>(tw)))),
                   static_cast<int>(std::lround(r.y + 0.5f * (h - static_cast<float>(size)))), size,
                   kInk);
    }
    if (name_w > 0.0f) {
        const Rectangle plate{r.x + num_w, r.y, name_w, h};
        DrawRectangleRec(plate, kPlate);
        const Color rust = side_color(core::Side::B);
        DrawRectangleLinesEx(plate, 1.0f, !doing.empty() ? kAmberC : in_combat ? rust : dimmed ? kPlateEdge : tint);
        board_text(name.c_str(), static_cast<int>(std::lround(plate.x + pad)),
                   static_cast<int>(std::lround(r.y + 0.5f * (h - static_cast<float>(size)))), size, kBoneText);
    }
}

void fill_terrain_shape(const BoardCamera& cam, const core::TerrainShape& shape, Color colour);  // below (M88)

// M133 (D-135): the cards' operation markers and tags, stacked under the middle of their objective, terrain area or
// unit: a marker as a diamond in its owner's colour (with the count when there are several), a tag as a small label
// on a dark plate edged in its owner's colour. Hover the place for the details (mission_tooltip, the unit's hover box).
// Placed last, each in the first place clear of the other labels round its subject's centre (above it first).
void draw_mission_marks(const core::GameState& state, const BoardCamera& cam, float ui_scale, LabelSpace& space) {
    const int size = 10 * std::max(1, static_cast<int>(std::lround(1.2f * ui_scale)));
    const float line = static_cast<float>(size) + 6.0f * ui_scale;
    for (const MissionMark& m : mission_marks(state)) {
        const Vector2 c = cam.to_screen(m.at);
        const Color owner = m.owner ? side_color(*m.owner) : Color{200, 200, 205, 255};
        const std::string text = m.marker ? (m.count > 1 ? std::to_string(m.count) + " markers" : std::string("marker"))
                                          : m.text;
        const float pad = 3.0f * ui_scale;
        const float gem = m.marker ? 7.0f * ui_scale : 0.0f;  // the diamond before a marker's words
        const float w = static_cast<float>(board_text_width(text.c_str(), size)) + 2.0f * pad + (m.marker ? 2.0f * gem + pad : 0.0f);
        const float h = static_cast<float>(size) + 4.0f * ui_scale;
        std::vector<Rectangle> options;
        for (const float k : {1.0f, -1.0f, 2.0f, -2.0f, 3.0f, -3.0f}) {
            options.push_back(Rectangle{c.x - 0.5f * w, c.y - k * line - 0.5f * h, w, h});
        }
        options.push_back(Rectangle{c.x + line, c.y - 0.5f * h, w, h});
        options.push_back(Rectangle{c.x - line - w, c.y - 0.5f * h, w, h});
        const Rectangle plate = space.place(options);
        DrawRectangleRec(plate, kPlate);
        DrawRectangleLinesEx(plate, 1.0f, owner);
        float x = plate.x + pad;
        if (m.marker) {
            const float y = plate.y + 0.5f * h;
            const Vector2 top{x + gem, y - gem};
            const Vector2 left{x, y};
            const Vector2 bottom{x + gem, y + gem};
            const Vector2 right{x + 2.0f * gem, y};
            DrawTriangle(top, left, bottom, owner);
            DrawTriangle(top, bottom, right, owner);
            x += 2.0f * gem + pad;
        }
        board_text(text.c_str(), static_cast<int>(std::lround(x)),
                   static_cast<int>(std::lround(plate.y + 0.5f * (h - static_cast<float>(size)))), size, kBoneText);
    }
}

// M168b (D-175): the markers rules placed (Surprise Assault's Tunnel Markers): each footprint filled in its player's
// colour, outlined, with its name below. Drawn under the bases. A Deathstrike's target marker with its missile still to
// fire is named at its circle's edge instead (App::draw_warhead, D-244).
void draw_rule_markers(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    const int size = 10 * std::max(1, static_cast<int>(std::lround(1.2f * ui_scale)));
    const std::vector<WarheadView> warheads = state.markers.empty() ? std::vector<WarheadView>{} : warhead_views(state);
    for (const RuleMarkerView& m : rule_marker_views(state)) {
        const Vector2 c = cam.to_screen(m.at);
        const float r = cam.to_px(m.radius_mm);
        const Color tint = side_color(m.side);
        DrawCircleV(c, r, ColorAlpha(tint, 0.55f));
        DrawRing(c, std::max(0.0f, r - 2.0f * ui_scale), r, 0.0f, 360.0f, 48, BLACK);
        if (std::any_of(warheads.begin(), warheads.end(),
                        [&](const WarheadView& v) { return v.at == m.at && v.side == m.side; })) {
            continue;
        }
        const int w = board_text_width(m.label.c_str(), size);
        board_text(m.label.c_str(), static_cast<int>(std::lround(c.x - 0.5f * static_cast<float>(w))),
                 static_cast<int>(std::lround(c.y + r + 3.0f * ui_scale)), size, RAYWHITE);
    }
}

// D-181 (item 20): the centre of the battlefield, a small cross with a dot; and, when an active mission card counts
// units within (or not within) X" of it, a dashed circle of each such X with its distance.
// The distances are written with the other labels (`space`), clear of them; the cross and the circles without it.
void draw_centre(const core::GameState& state, const BoardCamera& cam, float ui_scale, LabelSpace* space) {
    const CentreMarks marks = centre_marks(state);
    const Vector2 c = cam.to_screen(marks.centre);
    if (space == nullptr) {
        const float arm = 9.0f * ui_scale;
        const Color colour{231, 226, 215, 150};
        DrawLineEx(Vector2{c.x - arm, c.y}, Vector2{c.x + arm, c.y}, 1.5f * ui_scale, colour);
        DrawLineEx(Vector2{c.x, c.y - arm}, Vector2{c.x, c.y + arm}, 1.5f * ui_scale, colour);
    }
    const int size = static_cast<int>(std::lround(11.0f * ui_scale));
    for (const float mm : marks.radii_mm) {
        const float r = cam.to_px(mm);
        if (space == nullptr) {
            constexpr int kDashes = 48;
            for (int i = 0; i < kDashes; i += 2) {
                const float a0 = 360.0f * static_cast<float>(i) / kDashes;
                DrawRing(c, std::max(0.0f, r - ui_scale), r, a0, a0 + 360.0f / kDashes, 4, Color{216, 200, 155, 110});
            }
            continue;
        }
        const std::string text = std::to_string(static_cast<int>(std::lround(mm / core::MM_PER_INCH))) + "\" of centre";
        const float w = static_cast<float>(board_text_width(text.c_str(), size));
        const float h = static_cast<float>(size);
        const float d = r * 0.71f + 3.0f * ui_scale;
        const Rectangle at = space->place({Rectangle{c.x + d, c.y - d - h, w, h}, Rectangle{c.x - d - w, c.y - d - h, w, h},
                                           Rectangle{c.x + d, c.y + d, w, h}, Rectangle{c.x - d - w, c.y + d, w, h},
                                           Rectangle{c.x - 0.5f * w, c.y - r - h - 2.0f * ui_scale, w, h},
                                           Rectangle{c.x - 0.5f * w, c.y + r + 2.0f * ui_scale, w, h}});
        board_text(text.c_str(), static_cast<int>(std::lround(at.x)), static_cast<int>(std::lround(at.y)), size,
                   Color{216, 200, 155, 200});
    }
}

// D-084 (M86): the objective areas, filled with their controller's colour (neutral grey while neither player controls
// one), outlined, with their name and VP just above the area (where the models standing in it don't hide it). Drawn
// under the grid, the bases and their labels.
// D-281: drawn twice, the areas under the terrain features and then (`labels`) the kind's letter and the name over them:
// the ruins' walls were drawn across the names ("West expans on").
void draw_objectives(const core::GameState& state, const BoardCamera& cam, float ui_scale, LabelSpace* labels) {
    for (const ObjectiveMark& m : objective_marks(state)) {
        const Vector2 c = cam.to_screen(m.centre);
        const float r = cam.to_px(m.radius_mm);
        const Color tint = m.controller ? side_color(*m.controller) : Color{200, 200, 205, 255};
        // Look A: an objective nobody holds is a faint range ring; a held one is ringed in its controller's colour.
        const float thick = (m.secured ? 3.0f : 1.0f) * ui_scale;
        const float ring_alpha = m.controller ? 0.55f : 0.35f;
        float below_centre = 0.0f;  // Look A (D-190): the label goes inside the area, under its marker
        if (!labels && m.shape) {
            // M129 (D-131): a terrain objective: its polygon.
            fill_terrain_shape(cam, *m.shape, ColorAlpha(tint, m.controller ? 0.07f : 0.03f));
            draw_world_loop(cam, m.shape->vertices, thick, ColorAlpha(tint, ring_alpha));
        } else if (!labels) {
            DrawCircleV(c, r, ColorAlpha(tint, m.controller ? 0.07f : 0.03f));
            DrawRing(c, std::max(0.0f, r - thick), r, 0.0f, 360.0f, 96, ColorAlpha(tint, ring_alpha));
        }
        if (m.marker_radius_mm > 0.0f) {  // M93 (D-094): the 40 mm marker itself, inside its 3" range
            const float mr = cam.to_px(m.marker_radius_mm);
            below_centre = std::max(below_centre, mr);
            if (!labels) {
                // Look A: the marker a dark disc ringed in the controller's colour (bone while nobody holds it), its
                // kind's letter in the middle in the same colour.
                DrawCircleV(c, mr, ColorAlpha(kInk, 0.92f));
                DrawRing(c, std::max(0.0f, mr - 2.0f * ui_scale), mr, 0.0f, 360.0f, 48,
                         m.controller ? tint : kBoneText);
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
            if (labels) {
                board_text(letter, static_cast<int>(std::lround(c.x)) - lw / 2,
                           static_cast<int>(std::lround(c.y)) - ls / 2, ls,
                           m.controller ? tint : kBoneText);  // light on the dark table, marker or not
            }
        }
        if (m.consolidating && !labels) {  // M90 (D-091): the Objective Consolidation's area, outlined in gold
            if (m.shape) {
                draw_world_loop(cam, m.shape->vertices, thick + 3.0f * ui_scale, kAmberC);
            } else {
                DrawRing(c, r, r + 3.0f * ui_scale, 0.0f, 360.0f, 96, kAmberC);
            }
        }
        // Look A (D-190): the name inside the objective's own area, under its marker (or beside it while that place is
        // held), so two areas close together never carry each other's names (Joe's playtest: South centre's name was
        // drawn over North centre). The text shrinks to the area's width, and is left out when the area is too small
        // on screen to hold it.
        if (!labels) continue;
        // Look A: in capitals on a dark plate edged in the controller's colour (the mockups' "WEST · HELD 10 : 0"), and
        // taken in the labels' space first, so the units' tags move clear of it.
        // The plate reads "NAME · HELD 10 : 0": the name (with " SECURED" while secured, 14.03), HELD while a side
        // controls it, then Side A's number in its colour and Side B's in theirs (the level of control on the mission
        // pack, each side's VP elsewhere).
        std::string head = upper_ascii(m.name.empty() ? m.label : m.name);
        if (m.secured) head += " SECURED";
        if (m.controller) head += " \xC2\xB7 HELD";
        const std::string a_num = std::to_string(m.numbers[0]);
        const std::string sep = " : ";
        const std::string b_num = std::to_string(m.numbers[1]);
        const bool numbers = !m.name.empty();
        int size = static_cast<int>(std::lround(13.0f * ui_scale));
        const float room = 2.0f * r * 0.95f;
        const auto width_at = [&](int sz) {
            int w = board_text_width(head.c_str(), sz);
            if (numbers) {
                w += board_text_width("  ", sz) + board_text_width(a_num.c_str(), sz) + board_text_width(sep.c_str(), sz) +
                     board_text_width(b_num.c_str(), sz);
            }
            return w;
        };
        while (size > 9 && static_cast<float>(width_at(size)) > room) --size;
        if (m.controller && static_cast<float>(width_at(size)) > room) {
            // Too wide with " · HELD": the plate's edge in the controller's colour says it, so the name stays shown
            // once a side takes the objective.
            head.resize(head.size() - std::string(" \xC2\xB7 HELD").size());
            size = static_cast<int>(std::lround(13.0f * ui_scale));
            while (size > 9 && static_cast<float>(width_at(size)) > room) --size;
        }
        const int w = width_at(size);
        if (static_cast<float>(w) <= room || m.shape) {
            const float gap = 3.0f * ui_scale;
            const float pad = 4.0f * ui_scale;
            const float pw = static_cast<float>(w) + 2.0f * pad;
            const float ph = static_cast<float>(size) + 4.0f * ui_scale;
            // Look A (D-190, the board pass): the plate beside its marker as the mockups', in the first place clear of the
            // other labels and of every base: under the marker, above it, to its right, to its left (else the first of
            // them inside the board's visible area). A place beside the marker is offered only while the plate stays
            // inside the objective's own range, so two areas close together never carry each other's names.
            std::vector<Rectangle> places;
            if (below_centre > 0.0f) {
                places.push_back(Rectangle{c.x - pw * 0.5f, c.y + below_centre + gap - 2.0f * ui_scale, pw, ph});
                if (m.shape || below_centre + gap + ph <= r) {
                    places.push_back(Rectangle{c.x - pw * 0.5f, c.y - below_centre - gap - ph, pw, ph});
                }
                if (!m.shape && below_centre + gap + pw <= r) {
                    places.push_back(Rectangle{c.x + below_centre + gap, c.y - ph * 0.5f, pw, ph});
                    places.push_back(Rectangle{c.x - below_centre - gap - pw, c.y - ph * 0.5f, pw, ph});
                }
            } else {
                places.push_back(Rectangle{c.x - pw * 0.5f, c.y - ph * 0.5f, pw, ph});
            }
            if (m.shape) {
                // D-190 part 26: models often stand on the marker, so elsewhere on the objective's own ground, the nearest
                // to its marker first.
                std::vector<std::pair<float, Rectangle>> more;
                const core::Rect box = core::shape_bounds(*m.shape);
                const Vector2 lo = cam.to_screen(box.min_x, box.max_y);
                const Vector2 hi = cam.to_screen(box.max_x, box.min_y);
                for (float y = lo.y + 0.5f * ph; y <= hi.y; y += 0.5f * ph) {
                    for (float x = lo.x; x <= hi.x; x += 0.25f * pw) {
                        const core::Position at = cam.to_world(Vector2{x, y});
                        if (core::point_shape_signed_distance({at.x, at.y}, *m.shape) > 0.0) continue;
                        more.emplace_back(std::hypot(x - c.x, y - c.y), Rectangle{x - 0.5f * pw, y - 0.5f * ph, pw, ph});
                    }
                }
                std::stable_sort(more.begin(), more.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (const auto& [distance, place] : more) places.push_back(place);
            }
            const Rectangle plate = labels->place(places);
            const int tx = static_cast<int>(std::lround(plate.x + pad));
            const int ty = static_cast<int>(std::lround(plate.y + 2.0f * ui_scale));
            DrawRectangleRec(plate, kPlate);
            DrawRectangleLinesEx(plate, 1.0f, m.controller ? tint : kPlateEdge);
            int x = tx;
            board_text(head.c_str(), x, ty, size, kBoneText);
            if (numbers) {
                x += board_text_width(head.c_str(), size) + board_text_width("  ", size);
                board_text(a_num.c_str(), x, ty, size, side_color(core::Side::A));
                x += board_text_width(a_num.c_str(), size);
                board_text(sep.c_str(), x, ty, size, kDimText);
                x += board_text_width(sep.c_str(), size);
                board_text(b_num.c_str(), x, ty, size, side_color(core::Side::B));
            }
        }
    }
}

// M88 (D-087): terrain colours: areas a faint wash with a dashed-looking outline; features filled by category
// (Exposed a dusty brown, Light a light grey, Dense a dark stone grey with a light rim).
// Look A: the mockups' terrain, dark footprints with bone-coloured walls.
const Color kAreaFill{120, 116, 100, 255};
const Color kAreaEdge{150, 146, 128, 255};
const Color kExposedFill{96, 82, 62, 255};
// Dense walls solid bone bars and light obstacles a darker solid (D-190 part 24: an outline drew each wall as two bright
// lines, and pieces that meet as a tangle).
const Color kLightFill{118, 114, 102, 255};
const Color kDenseFill{201, 193, 170, 255};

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
        fill_terrain_shape(cam, m.shape, ColorAlpha(kAreaFill, m.obscuring ? 0.20f : 0.10f));
        outline_terrain_shape(cam, m.shape, 1.0f * ui_scale, ColorAlpha(kAreaEdge, m.obscuring ? 0.55f : 0.30f));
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
                break;
            case core::TerrainCategory::Dense:
                fill_terrain_shape(cam, m.shape, kDenseFill);
                break;
        }
    }
}

// Holds the places the models of a move in progress left, and their paths; whether any has moved.
bool hold_move(const core::GameState& state, const BoardCamera& cam, LabelSpace& space) {
    const core::Unit* unit = state.flow.move ? state.find_unit(state.flow.move->unit) : nullptr;
    if (unit == nullptr) return false;
    bool moved = false;
    for (const core::Model& m : unit->models) {
        const std::vector<core::Position> path = model_path(state, m.id);
        if (path.size() < 2) continue;
        moved = true;
        const Vector2 from = cam.to_screen(path.front());
        const float r = cam.to_px(std::max(m.base.diameter_mm, m.base.length_mm) * 0.5f);
        space.take_base(Rectangle{from.x - r, from.y - r, 2.0f * r, 2.0f * r});
        for (std::size_t i = 1; i < path.size(); ++i) {
            const Vector2 a = cam.to_screen(path[i - 1]);
            const Vector2 b = cam.to_screen(path[i]);
            constexpr int kSteps = 8;  // a slanted path as a row of small boxes
            for (int k = 0; k < kSteps; ++k) {
                const float t = (static_cast<float>(k) + 0.5f) / static_cast<float>(kSteps);
                const float w = std::max(4.0f, std::abs(b.x - a.x) / static_cast<float>(kSteps));
                const float h = std::max(4.0f, std::abs(b.y - a.y) / static_cast<float>(kSteps));
                space.take_base(Rectangle{a.x + (b.x - a.x) * t - 0.5f * w, a.y + (b.y - a.y) * t - 0.5f * h, w, h});
            }
        }
    }
    return moved;
}

// Look A (D-190, the board pass): no area names on the board, as the mockups; hovering an area names it with its
// features and rules (terrain_tooltip). Only the areas a decision offers by name (named_terrain_areas) carry theirs, on
// a plate clear of the other labels, so the player can find the one the list names.
void draw_area_names(const core::GameState& state, const BoardCamera& cam, const std::vector<std::size_t>& named,
                     float ui_scale, LabelSpace& space) {
    const int size = static_cast<int>(std::lround(12.0f * ui_scale));
    const float pad = 3.0f * ui_scale;
    for (const std::size_t i : named) {
        if (i >= state.terrain.size()) continue;
        const core::TerrainArea& a = state.terrain[i];
        if (a.objective) continue;  // the objective's plate names it
        const core::Rect b = core::shape_bounds(a.shape);
        const Vector2 top = cam.to_screen(0.5f * (b.min_x + b.max_x), b.max_y);
        const Vector2 bottom = cam.to_screen(0.5f * (b.min_x + b.max_x), b.min_y);
        const float w = static_cast<float>(board_text_width(a.name.c_str(), size)) + 2.0f * pad;
        const float h = static_cast<float>(size) + 2.0f * pad;
        const float x = top.x - 0.5f * w;
        const Rectangle r = space.place({Rectangle{x, 0.5f * (top.y + bottom.y - h), w, h}, Rectangle{x, top.y, w, h},
                                         Rectangle{x, bottom.y - h, w, h}, Rectangle{x, top.y - h, w, h},
                                         Rectangle{x, bottom.y, w, h}});
        DrawRectangleRec(r, kPlate);
        DrawRectangleLinesEx(r, 1.0f, kPlateEdge);
        board_text(a.name.c_str(), static_cast<int>(std::lround(r.x + pad)), static_cast<int>(std::lround(r.y + pad)), size,
                   kBoneText);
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

Color side_color(core::Side side) { return to_color(look_rgb(side)); }

// Look A: one colour a side (the mockups); the unit's number tells its units apart (D-065).
// A unit not on the battlefield (being set up, in reserves or embarked) has its side's colour too.
Color unit_color(const core::GameState& state, core::UnitId id) {
    const core::Unit* unit = core::find_unit_anywhere(state, id);
    return unit != nullptr ? side_color(unit->side) : to_color(unit_tint(state, id));
}

namespace {

// M118 (D-120): a deployment map's zones (each convex piece filled, the outline over them), the territory line dashed,
// and the Attacker's and the Defender's labels just inside their battlefield edges.
void fill_map_zones(const core::GameState& state, const BoardCamera& cam, std::optional<core::Side> highlighted_zone) {
    for (const ZoneView& z : zone_views(state)) {
        // D-185: neutral until the roll-off decides whose zone it is.
        const Color base = z.decided ? side_color(z.side) : Color{200, 200, 190, 255};
        const Color colour = ColorAlpha(base, highlighted_zone == z.side ? 0.26f : 0.05f);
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

}  // namespace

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

namespace {

void draw_map_lines(const core::GameState& state, const BoardCamera& cam, float ui_scale,
                    std::optional<core::Side> highlighted_zone) {
    for (const ZoneView& z : zone_views(state)) {
        const bool strong = highlighted_zone == z.side;
        const Color colour = ColorAlpha(z.decided ? side_color(z.side) : Color{200, 200, 190, 255}, strong ? 1.0f : 0.45f);
        for (const auto& seg : z.outline) {
            draw_dashed(cam.to_screen(seg[0]), cam.to_screen(seg[1]), (strong ? 3.0f : 1.5f) * ui_scale, 8.0f * ui_scale,
                        5.0f * ui_scale, colour);
        }
    }
    if (const auto line = territory_line(state)) {
        draw_dashed(cam.to_screen((*line)[0]), cam.to_screen((*line)[1]), 2.0f * ui_scale, 12.0f * ui_scale,
                    8.0f * ui_scale, Color{235, 235, 225, 90});
    }
}

void draw_role_labels(const core::GameState& state, const BoardCamera& cam, float ui_scale, LabelSpace& space) {
    const int size = static_cast<int>(std::lround(13.0f * ui_scale));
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
        int ty = static_cast<int>(std::lround(c.y)) - size / 2;
        // D-281: on a plate, as the objectives' labels, so a side's colour reads over its own zone's fill.
        const auto plate_at = [&](int x, int y) {
            return Rectangle{static_cast<float>(x - 4), static_cast<float>(y - 2), static_cast<float>(w + 8),
                             static_cast<float>(size + 4)};
        };
        // D-190 part 38: off the models standing there, along its own edge, the closest clear place first.
        const bool along_x = l.edge == core::BattlefieldEdge::North || l.edge == core::BattlefieldEdge::South;
        const Rectangle field = cam.to_screen(core::Rect{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm});
        std::vector<Rectangle> places{plate_at(tx, ty)};
        for (int step = 1; step <= 24; ++step) {
            for (const int way : {1, -1}) {
                const int by = way * step * size;
                const Rectangle r = along_x ? plate_at(tx + by, ty) : plate_at(tx, ty + by);
                if (r.x >= field.x && r.y >= field.y && r.x + r.width <= field.x + field.width &&
                    r.y + r.height <= field.y + field.height) {
                    places.push_back(r);
                }
            }
        }
        const Rectangle plate = space.place(places);
        tx = static_cast<int>(std::lround(plate.x)) + 4;
        ty = static_cast<int>(std::lround(plate.y)) + 2;
        DrawRectangleRec(plate, kPlate);
        const Color ink = l.decided ? ColorBrightness(side_color(l.side), 0.45f) : Color{225, 225, 215, 255};
        board_text(l.text.c_str(), tx, ty, size, ink);
    }
}

}  // namespace

void draw_busy_unit(const core::GameState& state, const BoardCamera& cam, float ui_scale);  // below (D-190)

void draw_board(const core::GameState& state, const BoardCamera& cam,
                const std::function<bool(core::UnitId)>& dimmed, std::optional<core::UnitId> emphasised,
                float ui_scale, const std::function<bool(core::UnitId, core::ModelId)>& model_dimmed,
                std::optional<core::Side> highlighted_zone, std::optional<Rectangle> visible,
                const std::vector<std::size_t>& named_areas,
                const std::vector<std::pair<core::UnitId, std::string>>& unit_words, const PlacingView& placing) {
    const core::Rect board{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm};
    DrawRectangleRec(cam.to_screen(board), kBoardFill);
    if (state.deployment_map) {
        fill_map_zones(state, cam, highlighted_zone);  // M118 (D-120)
    } else {
        for (const core::Side side : {core::Side::A, core::Side::B}) {
            const core::Rect zone = core::zone_rect(state.battlefield, state.side(side).deployment_zone.value());
            // M76: the zone a side is setting a unit up in, more strongly (D-082 part 2).
            DrawRectangleRec(cam.to_screen(zone),
                             ColorAlpha(side_color(side), highlighted_zone == side ? 0.26f : 0.05f));
        }
    }
    for (const core::Rect& r : placing.lit) DrawRectangleRec(cam.to_screen(r), ColorAlpha(side_color(placing.side), 0.26f));
    draw_terrain_areas(state, cam, ui_scale);  // M88 (D-087)
    draw_objectives(state, cam, ui_scale, nullptr);  // D-084 (M86)
    draw_grid(state.battlefield, cam);
    draw_centre(state, cam, ui_scale, nullptr);            // D-181 (item 20)
    draw_terrain_features(state, cam, ui_scale);  // M88: over the grid, under the bases
    draw_rule_markers(state, cam, ui_scale);      // M168b (D-175): under the bases
    DrawRectangleLinesEx(cam.to_screen(board), 1.0f, kEdge);
    draw_edge_ruler(state.battlefield, cam, ui_scale);  // look A
    if (state.deployment_map) {
        draw_map_lines(state, cam, ui_scale, highlighted_zone);  // M118 (D-120)
    } else if (highlighted_zone) {
        const core::Rect zone =
            core::zone_rect(state.battlefield, state.side(*highlighted_zone).deployment_zone.value());
        DrawRectangleLinesEx(cam.to_screen(zone), 3.0f * ui_scale, side_color(*highlighted_zone));
    }

    for (const core::Unit& unit : state.units) {
        const bool grey = dimmed && dimmed(unit.id);
        const Color tint = side_color(unit.side);  // look A: one colour a side (the number tells units apart, D-065)
        for (const core::Model& model : unit.models) {
            const bool model_grey = grey || (model_dimmed && model_dimmed(unit.id, model.id));
            draw_model(model, tint, cam, model_grey, emphasised == unit.id && !model_grey ? 2.0f * ui_scale : 0.0f);
        }
    }
    // Every label over every base (Joe's playtest of 2026-12-26), each clear of the ones before it: the busy unit's
    // ("Shooting"), the objectives' and the roles' first, then the units' tags, which move round them.
    // Every base is held too, so a label looks for a place clear of the models first.
    LabelSpace space(visible);
    draw_busy_unit(state, cam, ui_scale);  // Look A (D-190): its rings
    for (const core::Unit& unit : state.units) {
        for (const core::Model& model : unit.models) {
            const Vector2 mc = cam.to_screen(model.position);
            const float mr = cam.to_px(std::max(model.base.diameter_mm, model.base.length_mm) * 0.5f);
            space.take_base(Rectangle{mc.x - mr, mc.y - mr, 2.0f * mr, 2.0f * mr});
        }
    }
    for (const core::BasePose& p : placing.bases) {
        const Vector2 mc = cam.to_screen(p.position);
        const float mr = cam.to_px(std::max(p.base.diameter_mm, p.base.length_mm) * 0.5f);
        space.take_base(Rectangle{mc.x - mr, mc.y - mr, 2.0f * mr, 2.0f * mr});
    }
    // A move in progress: the places its models left and their paths are drawn over the board too (draw_move_in_progress),
    // so the labels keep clear of them (the recheck of 2026-12-27).
    const bool mid_move = hold_move(state, cam, space);
    if (state.deployment_map) draw_role_labels(state, cam, ui_scale, space);
    draw_objectives(state, cam, ui_scale, &space);  // D-281: the names over the walls
    // One tag a unit: the busy unit's first, then those with words, then the plain numbers.
    const std::optional<BusyUnit> busy = busy_unit(state);
    for (int pass = 0; pass < 3; ++pass) {
        for (const core::Unit& unit : state.units) {
            const auto style = unit_style(state, unit.id);
            if (!style || unit.models.empty()) continue;
            const auto told = std::find_if(unit_words.begin(), unit_words.end(), [&](const auto& w) { return w.first == unit.id; });
            const bool doing = told != unit_words.end() || (busy && busy->unit == unit.id);
            const bool engaged = core::is_engaged(state, unit);
            const bool named = emphasised == unit.id;
            if (pass != (doing ? 0 : engaged || named ? 1 : 2)) continue;
            // Mid-move the amber rings and the panel say whose move it is: its tag is the number alone.
            std::string word = told == unit_words.end() && doing && !(mid_move && state.flow.move->unit == unit.id) ? busy->doing : std::string();
            if (told != unit_words.end()) word = told->second;
            if (told == unit_words.end() && !word.empty()) word[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(word[0])));
            draw_unit_tag(unit, *style, side_color(unit.side), cam, !doing && dimmed && dimmed(unit.id), named, word, engaged,
                          ui_scale, space);
        }
    }
    draw_area_names(state, cam, named_areas, ui_scale, space);
    draw_mission_marks(state, cam, ui_scale, space);  // M133 (D-135)
    draw_centre(state, cam, ui_scale, &space);
}

// Look A (D-190): the unit the game is busy with (either side's: Joe's ask, to see which unit the enemy selected), each
// base ringed in amber; its tag says what it is doing (draw_unit_tag).
void draw_busy_unit(const core::GameState& state, const BoardCamera& cam, float ui_scale) {
    const std::optional<BusyUnit> busy = busy_unit(state);
    if (!busy) return;
    const core::Unit* unit = state.find_unit(busy->unit);
    if (unit == nullptr || unit->models.empty()) return;
    const Color amber = kAmberC;
    const float ring = 2.0f * ui_scale;
    for (const core::Model& m : unit->models) {
        const Vector2 c = cam.to_screen(m.position);
        const float r = cam.to_px(m.base.diameter_mm * 0.5f);
        if (m.base.shape == core::BaseShape::Round) {
            DrawRing(c, r + ring * 0.5f, r + ring * 1.5f, 0.0f, 360.0f, 48, amber);
        } else {
            draw_base_outline(cam, core::pose_of(m), ring * 0.5f, ring, amber);
        }
    }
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
