#include "layout_editor_screen.hpp"

#include <imgui.h>
#include <raylib.h>
#include <rlImGui.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

#include <nlohmann/json.hpp>

#include "battlefield_view.hpp"
#include "camera.hpp"
#include "core/data/text_file.hpp"
#include "core/geometry/units.hpp"
#include "core/state/mission.hpp"
#include "core/state/terrain.hpp"
#include "layout_editor.hpp"

namespace wh40k::client {
namespace {

namespace fs = std::filesystem;

const ImVec4 kTitleColour(1.0f, 0.85f, 0.4f, 1.0f);
const ImVec4 kErrorColour(1.0f, 0.5f, 0.45f, 1.0f);
const ImVec4 kOkColour(0.55f, 0.9f, 0.55f, 1.0f);
const Color kBoardFill{58, 66, 58, 255};
const Color kAreaFill{150, 140, 110, 255};
const Color kExposedFill{120, 96, 64, 255};
const Color kLightFill{150, 150, 145, 255};
const Color kDenseFill{78, 74, 70, 255};
const Color kSelected{255, 214, 64, 255};
const std::array<int, 4> kGdmissionsBoard{270, 759, 1382, 2277};  // the gdmissions layout images' battlefield (px)
constexpr float kPanelWidth = 400.0f;
constexpr float kHandlePx = 6.0f;
constexpr float kMmPerIn = 25.4f;

core::Position mm(PointIn p) { return core::Position{p.x * kMmPerIn, p.y * kMmPerIn, 0.0f}; }
PointIn in(const core::Position& p) { return PointIn{p.x / kMmPerIn, p.y / kMmPerIn}; }

Color objective_colour(std::optional<core::ObjectiveKind> k) {
    if (k == core::ObjectiveKind::Home) return Color{90, 150, 235, 255};
    if (k == core::ObjectiveKind::Central) return Color{235, 200, 70, 255};
    if (k == core::ObjectiveKind::Expansion) return Color{200, 110, 225, 255};
    return Color{200, 200, 205, 255};
}

Color feature_colour(std::optional<core::TerrainCategory> c) {
    if (c == core::TerrainCategory::Exposed) return kExposedFill;
    if (c == core::TerrainCategory::Light) return kLightFill;
    return kDenseFill;
}

void fill_shape(const BoardCamera& cam, const EditorShape& s, Color colour) {
    if (s.is_circle()) {
        DrawCircleV(cam.to_screen(mm(s.centre)), cam.to_px(0.5f * s.diameter * kMmPerIn), colour);
        return;
    }
    std::vector<Vector2> fan;
    for (const PointIn& p : s.polygon) fan.push_back(cam.to_screen(mm(p)));
    fan.push_back(fan.front());
    rlDisableBackfaceCulling();  // the screen's y runs down
    DrawTriangleFan(fan.data(), static_cast<int>(fan.size()), colour);
    rlEnableBackfaceCulling();
}

void outline_shape(const BoardCamera& cam, const EditorShape& s, float thick, Color colour) {
    if (s.is_circle()) {
        const float r = cam.to_px(0.5f * s.diameter * kMmPerIn);
        DrawRing(cam.to_screen(mm(s.centre)), std::max(0.0f, r - 0.5f * thick), r + 0.5f * thick, 0.0f, 360.0f, 64,
                 colour);
        return;
    }
    for (std::size_t k = 0; k < s.polygon.size(); ++k) {
        DrawLineEx(cam.to_screen(mm(s.polygon[k])), cam.to_screen(mm(s.polygon[(k + 1) % s.polygon.size()])), thick,
                   colour);
    }
}

void text_at(Vector2 at, const std::string& text, int size, Color colour) {
    const int w = MeasureText(text.c_str(), size);
    const int x = static_cast<int>(std::lround(at.x)) - w / 2;
    const int y = static_cast<int>(std::lround(at.y)) - size / 2;
    DrawText(text.c_str(), x + 1, y + 1, size, BLACK);
    DrawText(text.c_str(), x, y, size, colour);
}

std::string fmt(float v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", static_cast<double>(v));
    return buf;
}

enum class Drag { None, Move, Corner, Vertex, Rotate, Pan };

class EditorScreen {
public:
    EditorScreen(const LayoutEditorOptions& options, fs::path repo_root, float ui_scale, LayoutEditor editor)
        : options_(options), root_(std::move(repo_root)), scale_(ui_scale), editor_(std::move(editor)) {
        saved_text_ = fs::exists(options_.file) ? editor_.save_text() : std::string();
        for (const auto& e : fs::directory_iterator(root_ / "data/deployments")) {
            if (e.path().extension() == ".json") maps_.push_back("data/deployments/" + e.path().filename().string());
        }
        std::sort(maps_.begin(), maps_.end());
        if (options_.reference) {
            reference_ = LoadTexture(options_.reference->c_str());
            if (reference_.id != 0) SetTextureFilter(reference_, TEXTURE_FILTER_BILINEAR);
        }
        if (options_.select) {
            const std::vector<LayoutItemRef> all = editor_.items();
            if (*options_.select < all.size()) selected_ = all[*options_.select];
        }
    }
    ~EditorScreen() {
        if (reference_.id != 0) UnloadTexture(reference_);
    }
    EditorScreen(const EditorScreen&) = delete;
    EditorScreen& operator=(const EditorScreen&) = delete;

    void frame() {
        const Rectangle board{0.0f, 0.0f, static_cast<float>(GetScreenWidth()) - kPanelWidth * scale_,
                              static_cast<float>(GetScreenHeight())};
        const float w_mm = editor_.width_in() * kMmPerIn;
        const float d_mm = editor_.depth_in() * kMmPerIn;
        if (!fitted_ || board.width != fitted_board_.width || board.height != fitted_board_.height ||
            w_mm != fitted_w_ || d_mm != fitted_d_) {
            camera_.fit(w_mm, d_mm, board);
            fitted_ = true;
            fitted_board_ = board;
            fitted_w_ = w_mm;
            fitted_d_ = d_mm;
        }
        ClearBackground(Color{30, 32, 36, 255});
        draw_board(board);
        if (!ImGui::GetIO().WantCaptureMouse) handle_mouse(board);
        if (!ImGui::GetIO().WantCaptureKeyboard) handle_keys();
        draw_panel();
    }

private:
    // ---- Drawing ----
    void draw_board(const Rectangle& area) {
        BeginScissorMode(static_cast<int>(area.x), static_cast<int>(area.y), static_cast<int>(area.width),
                         static_cast<int>(area.height));
        const float w = editor_.width_in();
        const float d = editor_.depth_in();
        DrawRectangleRec(camera_.to_screen(core::Rect{0.0f, 0.0f, w * kMmPerIn, d * kMmPerIn}), kBoardFill);
        if (reference_.id != 0 && show_reference_) draw_reference();
        if (const std::optional<core::GameState>& s = editor_.preview()) {
            for (const ZoneView& z : zone_views(*s)) {
                const Color c = z.side == core::Side::A ? Color{70, 120, 220, 255} : Color{215, 75, 70, 255};
                for (const std::vector<core::Position>& piece : z.fill) {
                    EditorShape e;
                    for (const core::Position& p : piece) e.polygon.push_back(in(p));
                    fill_shape(camera_, e, ColorAlpha(c, zone_alpha_));
                }
                for (const auto& seg : z.outline) {
                    DrawLineEx(camera_.to_screen(seg[0]), camera_.to_screen(seg[1]), 2.0f * scale_, ColorAlpha(c, 0.9f));
                }
            }
            if (const auto line = territory_line(*s)) {
                DrawLineEx(camera_.to_screen((*line)[0]), camera_.to_screen((*line)[1]), 1.5f * scale_,
                           ColorAlpha(RAYWHITE, 0.6f));
            }
        }
        // A 6" grid and the battlefield's edge.
        for (float x = 6.0f; x < w; x += 6.0f) {
            DrawLineEx(camera_.to_screen(mm({x, 0.0f})), camera_.to_screen(mm({x, d})), 1.0f, ColorAlpha(RAYWHITE, 0.12f));
        }
        for (float y = 6.0f; y < d; y += 6.0f) {
            DrawLineEx(camera_.to_screen(mm({0.0f, y})), camera_.to_screen(mm({w, y})), 1.0f, ColorAlpha(RAYWHITE, 0.12f));
        }
        EditorShape edge;
        edge.polygon = {PointIn{0.0f, 0.0f}, PointIn{w, 0.0f}, PointIn{w, d}, PointIn{0.0f, d}};
        outline_shape(camera_, edge, 2.0f * scale_, ColorAlpha(RAYWHITE, 0.8f));

        const int label_size = 10 * std::max(1, static_cast<int>(std::lround(1.4f * scale_)));
        for (const LayoutItemRef& r : editor_.items()) {
            const std::optional<EditorShape> s = editor_.shape(r);
            if (!s) continue;
            switch (r.kind) {
                case LayoutItemKind::Area:
                    fill_shape(camera_, *s, ColorAlpha(kAreaFill, 0.25f * item_alpha_));
                    outline_shape(camera_, *s, 1.5f * scale_, ColorAlpha(Color{225, 215, 175, 255}, item_alpha_));
                    break;
                case LayoutItemKind::Objective: {
                    const Color c = objective_colour(editor_.kind(r));
                    if (s->marker) {
                        EditorShape range = *s;
                        range.diameter = s->diameter + 6.0f;
                        outline_shape(camera_, range, 1.5f * scale_, ColorAlpha(c, item_alpha_));
                    }
                    fill_shape(camera_, *s, ColorAlpha(c, 0.30f * item_alpha_));
                    outline_shape(camera_, *s, 2.5f * scale_, ColorAlpha(c, item_alpha_));
                    break;
                }
                case LayoutItemKind::Feature:
                    fill_shape(camera_, *s, ColorAlpha(feature_colour(editor_.category(r)), 0.9f * item_alpha_));
                    outline_shape(camera_, *s, 1.0f * scale_, ColorAlpha(BLACK, 0.7f * item_alpha_));
                    break;
            }
        }
        if (show_labels_) {
            for (const LayoutItemRef& r : editor_.items()) {
                if (r.kind == LayoutItemKind::Feature) continue;
                const std::optional<EditorShape> s = editor_.shape(r);
                if (!s) continue;
                text_at(camera_.to_screen(mm(shape_centre(*s))), editor_.name(r), label_size, RAYWHITE);
            }
        }
        if (selected_) draw_selection();
        // The cursor's place, in inches, at the bottom of the board.
        const core::Position cur = camera_.to_world(GetMousePosition());
        const std::string where = "x " + fmt(cur.x / kMmPerIn) + "\"  y " + fmt(cur.y / kMmPerIn) + "\"";
        DrawText(where.c_str(), 10, static_cast<int>(area.height) - label_size - 8, label_size, RAYWHITE);
        EndScissorMode();
    }

    void draw_reference() {
        const std::array<int, 4> b = options_.reference_board.value_or(kGdmissionsBoard);
        const float bw = static_cast<float>(b[2] - b[0] + 1);
        const float bh = static_cast<float>(b[3] - b[1] + 1);
        const float w = editor_.width_in() * kMmPerIn;
        const float d = editor_.depth_in() * kMmPerIn;
        // The image's corners on the battlefield (mm): its pixel (b[0], b[1]) is the north-west corner.
        const float x0 = -static_cast<float>(b[0]) / bw * w;
        const float y0 = d + static_cast<float>(b[1]) / bh * d;
        const float x1 = (static_cast<float>(reference_.width) - static_cast<float>(b[0])) / bw * w;
        const float y1 = d - (static_cast<float>(reference_.height) - static_cast<float>(b[1])) / bh * d;
        const Vector2 top_left = camera_.to_screen(x0, y0);
        const Vector2 bottom_right = camera_.to_screen(x1, y1);
        DrawTexturePro(reference_,
                       Rectangle{0.0f, 0.0f, static_cast<float>(reference_.width), static_cast<float>(reference_.height)},
                       Rectangle{top_left.x, top_left.y, bottom_right.x - top_left.x, bottom_right.y - top_left.y},
                       Vector2{0.0f, 0.0f}, 0.0f, ColorAlpha(WHITE, reference_alpha_));
    }

    void draw_selection() {
        const std::optional<EditorShape> s = editor_.shape(*selected_);
        if (!s) {
            selected_.reset();
            return;
        }
        EditorShape shown = *s;
        if (drag_ != Drag::None && drag_ != Drag::Pan) shown = dragged_shape();
        outline_shape(camera_, shown, 3.0f * scale_, kSelected);
        for (const Vector2& h : handles(shown)) {
            const float hp = kHandlePx * scale_;
            DrawRectangleRec(Rectangle{h.x - hp, h.y - hp, 2.0f * hp, 2.0f * hp}, kSelected);
            DrawRectangleLinesEx(Rectangle{h.x - hp, h.y - hp, 2.0f * hp, 2.0f * hp}, 1.0f, BLACK);
        }
        if (const std::optional<Vector2> rot = rotate_handle(shown)) {
            DrawLineEx(camera_.to_screen(mm(shape_centre(shown))), *rot, 1.0f, kSelected);
            DrawCircleV(*rot, kHandlePx * scale_, kSelected);
        }
    }

    // A rectangle's corners or a polygon's vertices (screen).
    std::vector<Vector2> handles(const EditorShape& s) const {
        std::vector<Vector2> out;
        for (const PointIn& p : s.polygon) out.push_back(camera_.to_screen(mm(p)));
        return out;
    }
    std::optional<Vector2> rotate_handle(const EditorShape& s) const {
        if (s.is_circle()) return std::nullopt;
        const std::optional<RectIn> r = as_rect(s.polygon);
        const PointIn c = shape_centre(s);
        float reach = 0.0f;
        for (const PointIn& p : s.polygon) reach = std::max(reach, std::hypot(p.x - c.x, p.y - c.y));
        const float a = (r ? r->angle_deg + 90.0f : 90.0f) * 3.14159265f / 180.0f;
        const PointIn at{c.x + std::cos(a) * (reach + 1.0f), c.y + std::sin(a) * (reach + 1.0f)};
        return camera_.to_screen(mm(at));
    }

    // ---- Input ----
    PointIn mouse_in() const { return in(camera_.to_world(GetMousePosition())); }
    PointIn snapped(PointIn p) const { return PointIn{snap_to(p.x, snap_), snap_to(p.y, snap_)}; }

    void handle_mouse(const Rectangle& area) {
        const Vector2 mouse = GetMousePosition();
        if (!CheckCollisionPointRec(mouse, area) && drag_ == Drag::None) return;
        const float wheel = GetMouseWheelMove();
        if (wheel != 0.0f) camera_.zoom_by(std::pow(1.15f, wheel), mouse);
        if (IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || IsMouseButtonDown(MOUSE_BUTTON_MIDDLE)) camera_.pan(GetMouseDelta());
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) start_drag(mouse);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && drag_ != Drag::None) finish_drag();
    }

    void start_drag(Vector2 mouse) {
        drag_start_ = mouse_in();
        if (selected_) {
            if (const std::optional<EditorShape> s = editor_.shape(*selected_)) {
                const float hp = 1.6f * kHandlePx * scale_;
                if (const std::optional<Vector2> rot = rotate_handle(*s);
                    rot && std::hypot(rot->x - mouse.x, rot->y - mouse.y) <= hp) {
                    drag_ = Drag::Rotate;
                    drag_shape_ = *s;
                    return;
                }
                const std::vector<Vector2> hs = handles(*s);
                for (std::size_t k = 0; k < hs.size(); ++k) {
                    if (std::abs(hs[k].x - mouse.x) <= hp && std::abs(hs[k].y - mouse.y) <= hp) {
                        drag_ = as_rect(s->polygon) ? Drag::Corner : Drag::Vertex;
                        drag_index_ = k;
                        drag_shape_ = *s;
                        return;
                    }
                }
            }
        }
        selected_ = editor_.pick(drag_start_);
        if (selected_) {
            drag_ = Drag::Move;
            drag_shape_ = *editor_.shape(*selected_);
        }
    }

    // The shape as the drag would leave it (drawn while dragging, applied on release).
    EditorShape dragged_shape() const {
        const PointIn now = mouse_in();
        EditorShape s = drag_shape_;
        switch (drag_) {
            case Drag::Move: {
                const PointIn delta = snapped(PointIn{now.x - drag_start_.x, now.y - drag_start_.y});
                if (s.is_circle()) {
                    s.centre = PointIn{s.centre.x + delta.x, s.centre.y + delta.y};
                } else {
                    for (PointIn& p : s.polygon) p = PointIn{p.x + delta.x, p.y + delta.y};
                }
                return s;
            }
            case Drag::Corner: {
                const RectIn r = drag_rect_corner(*as_rect(s.polygon), drag_index_, snapped(now));
                const std::array<PointIn, 4> c = rect_corners(r);
                s.polygon.assign(c.begin(), c.end());
                return s;
            }
            case Drag::Vertex: s.polygon[drag_index_] = snapped(now); return s;
            case Drag::Rotate: {
                std::optional<RectIn> r = as_rect(s.polygon);
                const PointIn c = shape_centre(s);
                const float a = std::atan2(now.y - c.y, now.x - c.x) * 180.0f / 3.14159265f - 90.0f;
                const float step = rotate_step_;
                float turn = a - (r ? r->angle_deg : 0.0f);
                turn = step > 0.0f ? std::round(turn / step) * step : turn;
                const float rad = turn * 3.14159265f / 180.0f;
                for (PointIn& p : s.polygon) {
                    const float dx = p.x - c.x;
                    const float dy = p.y - c.y;
                    p = PointIn{c.x + std::cos(rad) * dx - std::sin(rad) * dy, c.y + std::sin(rad) * dx + std::cos(rad) * dy};
                }
                return s;
            }
            case Drag::None:
            case Drag::Pan: return s;
        }
        return s;
    }

    void finish_drag() {
        if (selected_) {
            const PointIn now = mouse_in();
            switch (drag_) {
                case Drag::Move: editor_.move(*selected_, snapped(PointIn{now.x - drag_start_.x, now.y - drag_start_.y})); break;
                case Drag::Corner:
                    editor_.set_rect(*selected_, drag_rect_corner(*as_rect(drag_shape_.polygon), drag_index_, snapped(now)));
                    break;
                case Drag::Vertex: editor_.move_vertex(*selected_, drag_index_, snapped(now)); break;
                case Drag::Rotate: {
                    const EditorShape s = dragged_shape();
                    if (const std::optional<RectIn> r = as_rect(s.polygon)) {
                        editor_.set_rect(*selected_, *r);
                    } else {
                        const PointIn c = shape_centre(drag_shape_);
                        const PointIn a = drag_shape_.polygon.front();
                        const PointIn b = s.polygon.front();
                        const float turn = (std::atan2(b.y - c.y, b.x - c.x) - std::atan2(a.y - c.y, a.x - c.x)) * 180.0f /
                                           3.14159265f;
                        editor_.rotate(*selected_, turn);
                    }
                    break;
                }
                case Drag::None:
                case Drag::Pan: break;
            }
        }
        drag_ = Drag::None;
    }

    void handle_keys() {
        const bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        if (ctrl && IsKeyPressed(KEY_Z)) editor_.undo();
        if (ctrl && IsKeyPressed(KEY_S)) save();
        if (IsKeyPressed(KEY_ESCAPE)) selected_.reset();
        if (!selected_) return;
        if (IsKeyPressed(KEY_DELETE)) {
            editor_.remove(*selected_);
            selected_.reset();
            return;
        }
        if (IsKeyPressed(KEY_R)) editor_.rotate(*selected_, (shift ? -1.0f : 1.0f) * (ctrl ? 1.0f : 15.0f));
        if (IsKeyPressed(KEY_M)) {
            if (const std::optional<LayoutItemRef> m = editor_.mirror_copy(*selected_)) selected_ = m;
        }
        const float step = snap_ > 0.0f ? snap_ : 0.1f;
        if (IsKeyPressed(KEY_LEFT)) editor_.move(*selected_, PointIn{-step, 0.0f});
        if (IsKeyPressed(KEY_RIGHT)) editor_.move(*selected_, PointIn{step, 0.0f});
        if (IsKeyPressed(KEY_UP)) editor_.move(*selected_, PointIn{0.0f, step});
        if (IsKeyPressed(KEY_DOWN)) editor_.move(*selected_, PointIn{0.0f, -step});
    }

    void save() {
        const std::string text = editor_.save_text();
        try {
            core::write_text_file(options_.file, text);  // D-183: whole or not at all
        } catch (const std::exception& e) {
            message_ = std::string("Could not save: ") + e.what();
            return;
        }
        saved_text_ = text;
        message_ = "Saved " + options_.file;
    }

    // ---- The panel ----
    void draw_panel() {
        const float pw = kPanelWidth * scale_;
        ImGui::SetNextWindowPos(ImVec2(static_cast<float>(GetScreenWidth()) - pw, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(pw, static_cast<float>(GetScreenHeight())));
        ImGui::Begin("Terrain editor", nullptr, ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse);
        ImGui::TextColored(kTitleColour, "Terrain editor (M129, D-131)");
        ImGui::TextWrapped("%s", options_.file.c_str());
        const bool dirty = editor_.save_text() != saved_text_;
        ImGui::TextColored(dirty ? kErrorColour : kOkColour, "%s", dirty ? "Unsaved changes" : "Saved");
        if (ImGui::Button("Save (Ctrl+S)")) save();
        ImGui::SameLine();
        ImGui::BeginDisabled(!editor_.can_undo());
        if (ImGui::Button("Undo (Ctrl+Z)")) editor_.undo();
        ImGui::EndDisabled();
        if (!message_.empty()) ImGui::TextWrapped("%s", message_.c_str());

        const std::string map = editor_.json().value("deployment_map", std::string());
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##map", map.c_str())) {
            for (const std::string& m : maps_) {
                if (ImGui::Selectable(m.c_str(), m == map)) editor_.set_deployment_map(m);
            }
            ImGui::EndCombo();
        }

        ImGui::SeparatorText("Problems (core's layout checks)");
        if (const std::optional<std::string>& p = editor_.problem()) {
            ImGui::PushStyleColor(ImGuiCol_Text, kErrorColour);
            ImGui::TextWrapped("%s", p->c_str());
            ImGui::PopStyleColor();
        } else {
            ImGui::TextColored(kOkColour, "None: the layout loads.");
        }

        ImGui::SeparatorText("View");
        ImGui::SliderFloat("Reference", &reference_alpha_, 0.0f, 1.0f, "%.2f");
        ImGui::Checkbox("Show reference", &show_reference_);
        ImGui::SameLine();
        ImGui::Checkbox("Labels", &show_labels_);
        ImGui::SliderFloat("Items", &item_alpha_, 0.1f, 1.0f, "%.2f");
        ImGui::SliderFloat("Zones", &zone_alpha_, 0.0f, 0.6f, "%.2f");
        ImGui::InputFloat("Snap (in)", &snap_, 0.05f, 0.25f, "%.2f");
        snap_ = std::max(0.0f, snap_);
        ImGui::InputFloat("Turn snap (deg)", &rotate_step_, 1.0f, 15.0f, "%.0f");
        rotate_step_ = std::max(0.0f, rotate_step_);

        ImGui::SeparatorText("Add");
        const PointIn centre{0.5f * editor_.width_in(), 0.5f * editor_.depth_in()};
        if (ImGui::Button("Area")) selected_ = editor_.add_area(RectIn{centre, 6.0f, 4.0f, 0.0f});
        ImGui::SameLine();
        if (ImGui::Button("Objective")) selected_ = editor_.add_objective(new_kind_, RectIn{centre, 6.0f, 4.0f, 0.0f});
        ImGui::SameLine();
        ImGui::BeginDisabled(!selected_);
        if (ImGui::Button("Feature")) {
            const std::optional<EditorShape> s = selected_ ? editor_.shape(*selected_) : std::nullopt;
            const PointIn at = s ? shape_centre(*s) : centre;
            if (const auto f = editor_.add_feature(*selected_, RectIn{at, 3.0f, 0.5f, 0.0f}, new_category_, new_height_)) {
                selected_ = f;
            }
        }
        ImGui::EndDisabled();
        kind_combo("New objective", new_kind_);
        category_combo("New feature", new_category_);
        ImGui::InputFloat("New height (in)", &new_height_, 0.5f, 1.0f, "%.1f");

        if (selected_) draw_selected();

        ImGui::SeparatorText("Items");
        for (const LayoutItemRef& r : editor_.items()) {
            const std::string label = editor_.label(r) + "##" + std::to_string(static_cast<int>(r.kind)) + "_" +
                                      std::to_string(r.index) + "_" + std::to_string(r.feature);
            if (ImGui::Selectable(label.c_str(), selected_ == r)) selected_ = r;
        }
        ImGui::SeparatorText("Controls");
        ImGui::TextWrapped(
            "Left drag: move the item under the cursor, or a selected item's corner, vertex or turn handle. Right or "
            "middle drag: pan. Wheel: zoom. R / Shift+R: turn 15 degrees (Ctrl: 1). Arrows: move by the snap. M: a "
            "copy turned 180 degrees about the battlefield's centre. Delete: remove. Esc: deselect.");
        ImGui::End();
    }

    void draw_selected() {
        const LayoutItemRef r = *selected_;
        ImGui::SeparatorText("Selected");
        ImGui::TextWrapped("%s", editor_.label(r).c_str());
        const std::string current = editor_.name(r);
        if (name_for_ != r || name_source_ != current) {
            name_for_ = r;
            name_source_ = current;
            std::snprintf(name_buf_.data(), name_buf_.size(), "%s", current.c_str());
        }
        if (ImGui::InputText("Name", name_buf_.data(), name_buf_.size(), ImGuiInputTextFlags_EnterReturnsTrue)) {
            editor_.set_name(r, name_buf_.data());
        }
        if (r.kind == LayoutItemKind::Objective) {
            core::ObjectiveKind k = editor_.kind(r).value_or(core::ObjectiveKind::Unspecified);
            if (kind_combo("Kind", k)) editor_.set_kind(r, k);
        }
        if (r.kind == LayoutItemKind::Feature) {
            core::TerrainCategory c = editor_.category(r).value_or(core::TerrainCategory::Dense);
            if (category_combo("Category", c)) editor_.set_category(r, c);
            float h = editor_.height(r).value_or(0.0f);
            if (ImGui::InputFloat("Height (in)", &h, 0.5f, 1.0f, "%.2f", ImGuiInputTextFlags_EnterReturnsTrue)) {
                editor_.set_height(r, h);
            }
        }
        const std::optional<EditorShape> s = editor_.shape(r);
        if (s && !s->is_circle()) {
            if (const std::optional<RectIn> rect = as_rect(s->polygon)) {
                RectIn e = *rect;
                bool changed = false;
                const ImGuiInputTextFlags f = ImGuiInputTextFlags_EnterReturnsTrue;
                changed |= ImGui::InputFloat("Centre x", &e.centre.x, 0.0f, 0.0f, "%.3f", f);
                changed |= ImGui::InputFloat("Centre y", &e.centre.y, 0.0f, 0.0f, "%.3f", f);
                changed |= ImGui::InputFloat("Width", &e.width, 0.0f, 0.0f, "%.3f", f);
                changed |= ImGui::InputFloat("Depth", &e.depth, 0.0f, 0.0f, "%.3f", f);
                changed |= ImGui::InputFloat("Angle", &e.angle_deg, 0.0f, 0.0f, "%.2f", f);
                if (changed && e.width > 0.0f && e.depth > 0.0f) editor_.set_rect(r, e);
            } else {
                ImGui::Text("A polygon of %zu vertices", s->polygon.size());
            }
        } else if (s) {
            ImGui::Text("A circle at (%.2f, %.2f), %.2f\" across%s", static_cast<double>(s->centre.x),
                        static_cast<double>(s->centre.y), static_cast<double>(s->diameter), s->marker ? " (marker)" : "");
        }
        if (ImGui::Button("Turn 90")) editor_.rotate(r, 90.0f);
        ImGui::SameLine();
        if (ImGui::Button("Mirror copy (M)")) {
            if (const std::optional<LayoutItemRef> m = editor_.mirror_copy(r)) selected_ = m;
        }
        ImGui::SameLine();
        if (ImGui::Button("Delete")) {
            editor_.remove(r);
            selected_.reset();
        }
    }

    static bool kind_combo(const char* label, core::ObjectiveKind& k) {
        bool changed = false;
        if (ImGui::BeginCombo(label, std::string(core::objective_kind_name(k)).c_str())) {
            for (const core::ObjectiveKind c :
                 {core::ObjectiveKind::Home, core::ObjectiveKind::Central, core::ObjectiveKind::Expansion}) {
                if (ImGui::Selectable(std::string(core::objective_kind_name(c)).c_str(), c == k)) {
                    k = c;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    }
    static bool category_combo(const char* label, core::TerrainCategory& c) {
        bool changed = false;
        if (ImGui::BeginCombo(label, std::string(core::terrain_category_name(c)).c_str())) {
            for (const core::TerrainCategory t :
                 {core::TerrainCategory::Exposed, core::TerrainCategory::Light, core::TerrainCategory::Dense}) {
                if (ImGui::Selectable(std::string(core::terrain_category_name(t)).c_str(), t == c)) {
                    c = t;
                    changed = true;
                }
            }
            ImGui::EndCombo();
        }
        return changed;
    }

    LayoutEditorOptions options_;
    fs::path root_;
    float scale_ = 1.0f;
    LayoutEditor editor_;
    BoardCamera camera_;
    bool fitted_ = false;
    Rectangle fitted_board_{};
    float fitted_w_ = 0.0f;
    float fitted_d_ = 0.0f;
    Texture2D reference_{};
    std::vector<std::string> maps_;
    std::string saved_text_;
    std::string message_;
    std::optional<LayoutItemRef> selected_;
    Drag drag_ = Drag::None;
    std::size_t drag_index_ = 0;
    PointIn drag_start_;
    EditorShape drag_shape_;
    float reference_alpha_ = 0.6f;
    float item_alpha_ = 0.85f;
    float zone_alpha_ = 0.18f;
    bool show_reference_ = true;
    bool show_labels_ = true;
    float snap_ = 0.05f;
    float rotate_step_ = 1.0f;
    core::ObjectiveKind new_kind_ = core::ObjectiveKind::Expansion;
    core::TerrainCategory new_category_ = core::TerrainCategory::Dense;
    float new_height_ = 5.0f;
    std::optional<LayoutItemRef> name_for_;
    std::string name_source_;
    std::array<char, 128> name_buf_{};
};

}  // namespace

int run_layout_editor(const LayoutEditorOptions& options, const fs::path& repo_root, float ui_scale) {
    const core::JsonFileResolver files = [&repo_root](const std::string& path) {
        std::ifstream in(fs::path(path).is_absolute() ? fs::path(path) : repo_root / path, std::ios::binary);
        if (!in) throw std::runtime_error("cannot read '" + path + "'");
        return nlohmann::json::parse(in);
    };
    std::optional<LayoutEditor> editor;
    try {
        if (fs::exists(options.file)) {
            std::ifstream in(options.file, std::ios::binary);
            editor.emplace(nlohmann::ordered_json::parse(in), files);
        } else {
            editor.emplace(LayoutEditor::blank(fs::path(options.file).stem().string(),
                                               "data/deployments/hammer_and_anvil.json", files));
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "wh40k_client_2d: --layout-editor: %s\n", e.what());
        return 2;
    }
    EditorScreen screen(options, repo_root, ui_scale, std::move(*editor));
    int frames_left = options.screenshot ? 4 : -1;
    while (!WindowShouldClose() && frames_left != 0) {
        BeginDrawing();
        rlImGuiBegin();
        screen.frame();
        rlImGuiEnd();
        if (frames_left == 1) {
            Image shot = LoadImageFromScreen();
            ExportImage(shot, options.screenshot->c_str());
            UnloadImage(shot);
        }
        EndDrawing();
        if (frames_left > 0) --frames_left;
    }
    return 0;
}

}  // namespace wh40k::client
