#include "layout_editor.hpp"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>

#include "core/data/datasheet.hpp"
#include "core/state/mission.hpp"

namespace wh40k::client {

namespace {

using Json = nlohmann::ordered_json;

constexpr float kPi = 3.14159265358979f;
constexpr double kDecimals = 1000.0;     // the document keeps 0.001" (the file's numbers stay short)
constexpr float kRectTolIn = 0.01f;      // as_rect: a parallelogram with right angles within this (inches)
constexpr float kMarkerDiameterIn = core::kObjectiveMarkerDiameterMm / 25.4f;
constexpr float kMarkerRangeIn = core::kObjectiveMarkerRangeMm / 25.4f;
constexpr std::size_t kUndoDepth = 200;

double rounded(double v) { return std::round(v * kDecimals) / kDecimals; }

PointIn add(PointIn a, PointIn b) { return PointIn{a.x + b.x, a.y + b.y}; }
PointIn sub(PointIn a, PointIn b) { return PointIn{a.x - b.x, a.y - b.y}; }
float dot(PointIn a, PointIn b) { return a.x * b.x + a.y * b.y; }
float cross(PointIn a, PointIn b) { return a.x * b.y - a.y * b.x; }
float length(PointIn a) { return std::sqrt(dot(a, a)); }

PointIn turned(PointIn p, PointIn about, float degrees) {
    if (degrees == 0.0f) return p;
    const float a = degrees * kPi / 180.0f;
    const float c = std::cos(a);
    const float s = std::sin(a);
    const PointIn d = sub(p, about);
    return PointIn{about.x + c * d.x - s * d.y, about.y + s * d.x + c * d.y};
}

float normal_angle(float deg) {
    float a = std::fmod(deg, 180.0f);
    if (a < 0.0f) a += 180.0f;
    if (a >= 180.0f - 1e-4f) a = 0.0f;
    return a;
}

Json point_json(PointIn p) { return Json::array({rounded(p.x), rounded(p.y)}); }

std::vector<PointIn> read_polygon(const Json& poly) {
    std::vector<PointIn> out;
    if (!poly.is_array()) return out;
    for (const Json& v : poly) {
        if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) return {};
        out.push_back(PointIn{v[0].get<float>(), v[1].get<float>()});
    }
    double area = 0.0;
    for (std::size_t k = 0; k < out.size(); ++k) {
        const PointIn& a = out[k];
        const PointIn& b = out[(k + 1) % out.size()];
        area += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
    }
    if (area < 0.0) std::reverse(out.begin(), out.end());  // counter-clockwise, as core stores it
    return out;
}

Json polygon_json(const std::vector<PointIn>& polygon) {
    Json out = Json::array();
    for (const PointIn& p : polygon) out.push_back(point_json(p));
    return out;
}

float number_or(const Json& j, const char* key, float fallback) {
    return j.is_object() && j.contains(key) && j.at(key).is_number() ? j.at(key).get<float>() : fallback;
}

// An objective's shape: its polygon, its marker's circle or its own circle.
std::optional<EditorShape> objective_shape_of(const Json& o) {
    if (!o.is_object()) return std::nullopt;
    EditorShape s;
    if (o.contains("polygon_in")) {
        s.polygon = read_polygon(o.at("polygon_in"));
        if (s.polygon.size() < 3) return std::nullopt;
        return s;
    }
    s.centre = PointIn{number_or(o, "x_in", 0.0f), number_or(o, "y_in", 0.0f)};
    s.marker = o.contains("marker") && o.at("marker").is_boolean() && o.at("marker").get<bool>();
    s.diameter = s.marker ? kMarkerDiameterIn : number_or(o, "diameter_in", 0.0f);
    return s;
}

// An area's or a feature's shape: "polygon_in" or "circle_in".
std::optional<EditorShape> terrain_shape_of(const Json& t) {
    if (!t.is_object()) return std::nullopt;
    EditorShape s;
    if (t.contains("polygon_in")) {
        s.polygon = read_polygon(t.at("polygon_in"));
        if (s.polygon.size() < 3) return std::nullopt;
        return s;
    }
    if (!t.contains("circle_in")) return std::nullopt;
    const Json& c = t.at("circle_in");
    s.centre = PointIn{number_or(c, "x", 0.0f), number_or(c, "y", 0.0f)};
    s.diameter = number_or(c, "diameter", 0.0f);
    return s;
}

void write_objective_shape(Json& o, const EditorShape& s) {
    if (!s.is_circle()) {
        for (const char* key : {"x_in", "y_in", "diameter_in", "marker"}) o.erase(key);
        o["polygon_in"] = polygon_json(s.polygon);
        return;
    }
    o["x_in"] = rounded(s.centre.x);
    o["y_in"] = rounded(s.centre.y);
}

void write_terrain_shape(Json& t, const EditorShape& s) {
    if (!s.is_circle()) {
        t.erase("circle_in");
        t["polygon_in"] = polygon_json(s.polygon);
        return;
    }
    t["circle_in"]["x"] = rounded(s.centre.x);
    t["circle_in"]["y"] = rounded(s.centre.y);
}

EditorShape transformed(EditorShape s, PointIn about, float degrees, PointIn delta) {
    if (s.is_circle()) {
        s.centre = add(turned(s.centre, about, degrees), delta);
        return s;
    }
    for (PointIn& p : s.polygon) p = add(turned(p, about, degrees), delta);
    return s;
}

std::string with_suffix(const std::string& name) { return name + " (mirror)"; }

Json& areas_of(Json& doc) {
    if (!doc.contains("terrain") || !doc["terrain"].is_object()) doc["terrain"] = Json{{"areas", Json::array()}};
    if (!doc["terrain"].contains("areas") || !doc["terrain"]["areas"].is_array()) doc["terrain"]["areas"] = Json::array();
    return doc["terrain"]["areas"];
}
const Json* areas_of(const Json& doc) {
    if (!doc.contains("terrain") || !doc.at("terrain").is_object()) return nullptr;
    const Json& t = doc.at("terrain");
    if (!t.contains("areas") || !t.at("areas").is_array()) return nullptr;
    return &t.at("areas");
}
Json& objectives_of(Json& doc) {
    if (!doc.contains("objectives") || !doc["objectives"].is_array()) doc["objectives"] = Json::array();
    return doc["objectives"];
}
const Json* objectives_of(const Json& doc) {
    return doc.contains("objectives") && doc.at("objectives").is_array() ? &doc.at("objectives") : nullptr;
}
Json& features_of(Json& area) {
    if (!area.contains("features") || !area["features"].is_array()) area["features"] = Json::array();
    return area["features"];
}

std::string string_or(const Json& j, const char* key, std::string fallback) {
    return j.is_object() && j.contains(key) && j.at(key).is_string() ? j.at(key).get<std::string>() : fallback;
}

bool is_linked(const Json& area) { return area.is_object() && area.contains("objective"); }

std::string format_in(float v) {
    const double r = std::round(static_cast<double>(v) * 100.0) / 100.0;
    std::string s = std::to_string(r);
    s.erase(s.find_last_not_of('0') + 1);
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

// Rounds every number the editor writes (0.001").
void round_numbers(Json& j) {
    if (j.is_number_float()) {
        j = rounded(j.get<double>());
    } else if (j.is_array() || j.is_object()) {
        for (Json& v : j) round_numbers(v);
    }
}

}  // namespace

// ---- The geometry helpers ----

std::array<PointIn, 4> rect_corners(const RectIn& r) {
    const float a = r.angle_deg * kPi / 180.0f;
    const PointIn u{std::cos(a), std::sin(a)};
    const PointIn v{-u.y, u.x};
    const float hw = 0.5f * r.width;
    const float hd = 0.5f * r.depth;
    const auto at = [&](float sx, float sy) {
        return PointIn{r.centre.x + u.x * sx * hw + v.x * sy * hd, r.centre.y + u.y * sx * hw + v.y * sy * hd};
    };
    return {at(-1.0f, -1.0f), at(1.0f, -1.0f), at(1.0f, 1.0f), at(-1.0f, 1.0f)};
}

std::optional<RectIn> as_rect(const std::vector<PointIn>& p) {
    if (p.size() != 4) return std::nullopt;
    const PointIn e0 = sub(p[1], p[0]);
    const PointIn e1 = sub(p[2], p[1]);
    const PointIn e2 = sub(p[3], p[2]);
    const PointIn e3 = sub(p[0], p[3]);
    const float w = 0.5f * (length(e0) + length(e2));
    const float d = 0.5f * (length(e1) + length(e3));
    if (w <= kRectTolIn || d <= kRectTolIn) return std::nullopt;
    if (length(add(e0, e2)) > kRectTolIn || length(add(e1, e3)) > kRectTolIn) return std::nullopt;  // a parallelogram
    if (std::abs(dot(e0, e1)) / std::max(length(e0), length(e1)) > kRectTolIn) return std::nullopt;  // right angles
    if (cross(e0, e1) <= 0.0f) return std::nullopt;  // counter-clockwise
    RectIn r;
    r.centre = PointIn{0.25f * (p[0].x + p[1].x + p[2].x + p[3].x), 0.25f * (p[0].y + p[1].y + p[2].y + p[3].y)};
    const float angle = std::atan2(e0.y, e0.x) * 180.0f / kPi;
    r.angle_deg = normal_angle(angle);
    // rect_corners starts at the turned (-w/2, -d/2) corner; turning by 180 degrees swaps the corners, not the size.
    r.width = w;
    r.depth = d;
    return r;
}

RectIn drag_rect_corner(const RectIn& r, std::size_t corner, PointIn to, float min_size) {
    const std::array<PointIn, 4> c = rect_corners(r);
    const PointIn opposite = c[(corner + 2) % 4];
    const float a = r.angle_deg * kPi / 180.0f;
    const PointIn u{std::cos(a), std::sin(a)};
    const PointIn v{-u.y, u.x};
    const PointIn d = sub(to, opposite);
    const float sx = (corner == 1 || corner == 2) ? 1.0f : -1.0f;
    const float sy = corner >= 2 ? 1.0f : -1.0f;
    RectIn out = r;
    out.width = std::max(min_size, sx * dot(d, u));
    out.depth = std::max(min_size, sy * dot(d, v));
    out.centre = PointIn{opposite.x + u.x * sx * 0.5f * out.width + v.x * sy * 0.5f * out.depth,
                         opposite.y + u.y * sx * 0.5f * out.width + v.y * sy * 0.5f * out.depth};
    return out;
}

PointIn shape_centre(const EditorShape& s) {
    if (s.is_circle()) return s.centre;
    PointIn c;
    for (const PointIn& p : s.polygon) c = add(c, p);
    const float n = static_cast<float>(s.polygon.size());
    return PointIn{c.x / n, c.y / n};
}

PointIn mirrored(PointIn p, float width, float depth) { return PointIn{width - p.x, depth - p.y}; }

float snap_to(float v, float step) {
    if (!(step > 0.0f)) return v;
    return std::round(v / step) * step;
}

bool shape_contains(const EditorShape& s, PointIn p) {
    if (s.is_circle()) {
        const float r = 0.5f * (s.marker ? s.diameter + 2.0f * kMarkerRangeIn : s.diameter);
        return length(sub(p, s.centre)) <= r;
    }
    for (std::size_t k = 0; k < s.polygon.size(); ++k) {
        const PointIn& a = s.polygon[k];
        const PointIn& b = s.polygon[(k + 1) % s.polygon.size()];
        if (cross(sub(b, a), sub(p, a)) < -1e-5f) return false;
    }
    return true;
}

// ---- The document ----

LayoutEditor::LayoutEditor(nlohmann::ordered_json layout, core::JsonFileResolver files)
    : doc_(std::move(layout)), files_(std::move(files)) {
    changed();
}

LayoutEditor LayoutEditor::blank(std::string name, std::string deployment_map, core::JsonFileResolver files) {
    Json doc = Json::object();
    doc["kind"] = "vibehammer-layout";
    doc["name"] = std::move(name);
    doc["rule"] = "D-131";
    doc["deployment_map"] = std::move(deployment_map);
    doc["objectives"] = Json::array();
    doc["terrain"] = Json{{"areas", Json::array()}};
    return LayoutEditor(std::move(doc), std::move(files));
}

std::string LayoutEditor::save_text() const { return doc_.dump(2) + "\n"; }

void LayoutEditor::edit() {
    undo_.push_back(doc_);
    if (undo_.size() > kUndoDepth) undo_.erase(undo_.begin());
}

bool LayoutEditor::undo() {
    if (undo_.empty()) return false;
    doc_ = std::move(undo_.back());
    undo_.pop_back();
    changed();
    return true;
}

void LayoutEditor::changed() {
    if (doc_.contains("objectives")) round_numbers(doc_["objectives"]);
    if (doc_.contains("terrain")) round_numbers(doc_["terrain"]);
    try {
        const Json map = files_(string_or(doc_, "deployment_map", ""));
        width_in_ = map.at("battlefield_in").at("width").get<float>();
        depth_in_ = map.at("battlefield_in").at("depth").get<float>();
    } catch (const std::exception&) {
        // the size stays; problem() names the map
    }
    try {
        preview_ = core::layout_preview_state(nlohmann::json::parse(doc_.dump()), files_);
        problem_.reset();
    } catch (const std::exception& e) {
        problem_ = e.what();
    }
}

Json* LayoutEditor::item_json(LayoutItemRef ref) {
    return const_cast<Json*>(static_cast<const LayoutEditor*>(this)->item_json(ref));
}

const Json* LayoutEditor::item_json(LayoutItemRef ref) const {
    if (ref.kind == LayoutItemKind::Objective) {
        const Json* o = objectives_of(doc_);
        return o != nullptr && ref.index < o->size() ? &(*o)[ref.index] : nullptr;
    }
    const Json* areas = areas_of(doc_);
    if (areas == nullptr || ref.index >= areas->size()) return nullptr;
    const Json& area = (*areas)[ref.index];
    if (ref.kind == LayoutItemKind::Area) return &area;
    if (!area.contains("features") || !area.at("features").is_array() || ref.feature >= area.at("features").size()) {
        return nullptr;
    }
    return &area.at("features")[ref.feature];
}

std::vector<std::size_t> LayoutEditor::linked_areas(const std::string& objective) const {
    std::vector<std::size_t> out;
    if (const Json* areas = areas_of(doc_)) {
        for (std::size_t i = 0; i < areas->size(); ++i) {
            if (string_or((*areas)[i], "objective", "\x01") == objective) out.push_back(i);
        }
    }
    return out;
}

std::vector<LayoutItemRef> LayoutEditor::items() const {
    std::vector<LayoutItemRef> out;
    const Json* areas = areas_of(doc_);
    if (areas != nullptr) {
        for (std::size_t i = 0; i < areas->size(); ++i) {
            if (!is_linked((*areas)[i]) && terrain_shape_of((*areas)[i])) out.push_back({LayoutItemKind::Area, i, 0});
        }
    }
    if (const Json* objectives = objectives_of(doc_)) {
        for (std::size_t i = 0; i < objectives->size(); ++i) {
            if (objective_shape_of((*objectives)[i])) out.push_back({LayoutItemKind::Objective, i, 0});
        }
    }
    if (areas != nullptr) {
        for (std::size_t i = 0; i < areas->size(); ++i) {
            const Json& a = (*areas)[i];
            if (!a.is_object() || !a.contains("features") || !a.at("features").is_array()) continue;
            for (std::size_t k = 0; k < a.at("features").size(); ++k) {
                if (terrain_shape_of(a.at("features")[k])) out.push_back({LayoutItemKind::Feature, i, k});
            }
        }
    }
    return out;
}

std::string LayoutEditor::name(LayoutItemRef ref) const {
    const Json* j = item_json(ref);
    return j != nullptr ? string_or(*j, "name", "") : std::string();
}

std::string LayoutEditor::label(LayoutItemRef ref) const {
    const Json* j = item_json(ref);
    if (j == nullptr) return "";
    const std::string n = "'" + string_or(*j, "name", "") + "'";
    switch (ref.kind) {
        case LayoutItemKind::Objective: {
            const std::string k = string_or(*j, "kind", "");
            return "Objective " + n + (k.empty() ? "" : " (" + k + ")");
        }
        case LayoutItemKind::Area: return "Area " + n;
        case LayoutItemKind::Feature: {
            std::string s = "Feature " + n + " (" + string_or(*j, "category", "?");
            if (j->contains("height_in") && j->at("height_in").is_number()) {
                s += ", " + format_in(j->at("height_in").get<float>()) + "\"";
            }
            return s + ") in '" + name(LayoutItemRef{LayoutItemKind::Area, ref.index, 0}) + "'";
        }
    }
    return "";
}

std::optional<EditorShape> LayoutEditor::shape(LayoutItemRef ref) const {
    const Json* j = item_json(ref);
    if (j == nullptr) return std::nullopt;
    if (ref.kind == LayoutItemKind::Objective) return objective_shape_of(*j);
    if (ref.kind == LayoutItemKind::Area && is_linked(*j)) {
        if (const Json* objectives = objectives_of(doc_)) {
            for (const Json& o : *objectives) {
                if (string_or(o, "name", "\x01") == string_or(*j, "objective", "")) return objective_shape_of(o);
            }
        }
        return std::nullopt;
    }
    return terrain_shape_of(*j);
}

std::optional<LayoutItemRef> LayoutEditor::pick(PointIn p) const {
    const std::vector<LayoutItemRef> all = items();
    for (const LayoutItemKind kind : {LayoutItemKind::Feature, LayoutItemKind::Objective, LayoutItemKind::Area}) {
        for (auto it = all.rbegin(); it != all.rend(); ++it) {
            if (it->kind != kind) continue;
            const std::optional<EditorShape> s = shape(*it);
            if (s && shape_contains(*s, p)) return *it;
        }
    }
    return std::nullopt;
}

void LayoutEditor::transform_item(LayoutItemRef ref, PointIn about, float degrees, PointIn delta, bool carry) {
    Json* j = item_json(ref);
    if (j == nullptr) return;
    const auto carry_area = [&](Json& area) {
        for (Json& f : features_of(area)) {
            if (const std::optional<EditorShape> s = terrain_shape_of(f)) {
                write_terrain_shape(f, transformed(*s, about, degrees, delta));
            }
        }
    };
    if (ref.kind == LayoutItemKind::Objective) {
        if (const std::optional<EditorShape> s = objective_shape_of(*j)) {
            write_objective_shape(*j, transformed(*s, about, degrees, delta));
        }
        if (carry) {
            for (const std::size_t i : linked_areas(string_or(*j, "name", "\x01"))) carry_area(areas_of(doc_)[i]);
        }
        return;
    }
    if (const std::optional<EditorShape> s = terrain_shape_of(*j)) {
        write_terrain_shape(*j, transformed(*s, about, degrees, delta));
    }
    if (ref.kind == LayoutItemKind::Area && carry) carry_area(*j);
}

void LayoutEditor::move(LayoutItemRef ref, PointIn delta) {
    if (item_json(ref) == nullptr || (delta.x == 0.0f && delta.y == 0.0f)) return;
    edit();
    transform_item(ref, PointIn{}, 0.0f, delta, true);
    changed();
}

void LayoutEditor::rotate(LayoutItemRef ref, float degrees) {
    const std::optional<EditorShape> s = shape(ref);
    if (!s || degrees == 0.0f) return;
    edit();
    transform_item(ref, shape_centre(*s), degrees, PointIn{}, true);
    changed();
}

void LayoutEditor::set_rect(LayoutItemRef ref, const RectIn& r) {
    const std::optional<EditorShape> s = shape(ref);
    Json* j = item_json(ref);
    if (!s || j == nullptr) return;
    edit();
    // The features follow the item's centre and, for a rectangle, its turn.
    const PointIn old_centre = shape_centre(*s);
    float turn = 0.0f;
    if (const std::optional<RectIn> old = s->is_circle() ? std::nullopt : as_rect(s->polygon)) {
        turn = r.angle_deg - old->angle_deg;
    }
    const PointIn delta = sub(r.centre, old_centre);
    const std::array<PointIn, 4> corners = rect_corners(r);
    EditorShape poly;
    poly.polygon.assign(corners.begin(), corners.end());
    if (ref.kind == LayoutItemKind::Objective) {
        const std::string n = string_or(*j, "name", "\x01");
        for (const std::size_t i : linked_areas(n)) {
            for (Json& f : features_of(areas_of(doc_)[i])) {
                if (const std::optional<EditorShape> fs = terrain_shape_of(f)) {
                    write_terrain_shape(f, transformed(*fs, old_centre, turn, delta));
                }
            }
        }
        write_objective_shape(*j, poly);
    } else {
        if (ref.kind == LayoutItemKind::Area) {
            for (Json& f : features_of(*j)) {
                if (const std::optional<EditorShape> fs = terrain_shape_of(f)) {
                    write_terrain_shape(f, transformed(*fs, old_centre, turn, delta));
                }
            }
        }
        write_terrain_shape(*j, poly);
    }
    changed();
}

void LayoutEditor::move_vertex(LayoutItemRef ref, std::size_t k, PointIn to) {
    std::optional<EditorShape> s = shape(ref);
    Json* j = item_json(ref);
    if (!s || j == nullptr || s->is_circle() || k >= s->polygon.size()) return;
    edit();
    s->polygon[k] = to;
    if (ref.kind == LayoutItemKind::Objective) {
        write_objective_shape(*j, *s);
    } else {
        write_terrain_shape(*j, *s);
    }
    changed();
}

std::string LayoutEditor::unused_name(const std::string& prefix) const {
    std::vector<std::string> used;
    if (const Json* objectives = objectives_of(doc_)) {
        for (const Json& o : *objectives) used.push_back(string_or(o, "name", ""));
    }
    if (const Json* areas = areas_of(doc_)) {
        for (const Json& a : *areas) {
            used.push_back(string_or(a, "name", ""));
            if (a.is_object() && a.contains("features") && a.at("features").is_array()) {
                for (const Json& f : a.at("features")) used.push_back(string_or(f, "name", ""));
            }
        }
    }
    for (int n = 1;; ++n) {
        std::string candidate = prefix + " " + std::to_string(n);
        if (std::find(used.begin(), used.end(), candidate) == used.end()) return candidate;
    }
}

LayoutItemRef LayoutEditor::add_area(const RectIn& r) {
    edit();
    const std::array<PointIn, 4> c = rect_corners(r);
    Json area = Json::object();
    area["name"] = unused_name("Area");
    area["polygon_in"] = polygon_json(std::vector<PointIn>(c.begin(), c.end()));
    area["features"] = Json::array();
    Json& areas = areas_of(doc_);
    areas.push_back(std::move(area));
    const LayoutItemRef ref{LayoutItemKind::Area, areas.size() - 1, 0};
    changed();
    return ref;
}

std::optional<LayoutItemRef> LayoutEditor::add_feature(LayoutItemRef owner, const RectIn& r,
                                                       core::TerrainCategory category, float height_in) {
    const Json* o = item_json(owner);
    if (o == nullptr) return std::nullopt;
    edit();
    std::size_t area_index = owner.index;
    if (owner.kind == LayoutItemKind::Objective) {
        const std::string n = string_or(*o, "name", "\x01");
        const std::vector<std::size_t> linked = linked_areas(n);
        if (linked.empty()) {
            Json area = Json::object();
            area["name"] = n;
            area["objective"] = n;
            area["features"] = Json::array();
            areas_of(doc_).push_back(std::move(area));
            area_index = areas_of(doc_).size() - 1;
        } else {
            area_index = linked.front();
        }
    }
    const std::array<PointIn, 4> c = rect_corners(r);
    Json f = Json::object();
    f["name"] = unused_name("Feature");
    f["category"] = std::string(core::terrain_category_name(category));
    if (category == core::TerrainCategory::Dense) f["height_in"] = rounded(height_in);  // D-087: dense only
    f["polygon_in"] = polygon_json(std::vector<PointIn>(c.begin(), c.end()));
    Json& features = features_of(areas_of(doc_)[area_index]);
    features.push_back(std::move(f));
    const LayoutItemRef ref{LayoutItemKind::Feature, area_index, features.size() - 1};
    changed();
    return ref;
}

LayoutItemRef LayoutEditor::add_objective(core::ObjectiveKind kind, const RectIn& r) {
    edit();
    const std::string n = unused_name("Objective");
    const std::array<PointIn, 4> c = rect_corners(r);
    Json o = Json::object();
    o["name"] = n;
    o["kind"] = std::string(core::objective_kind_name(kind));
    o["polygon_in"] = polygon_json(std::vector<PointIn>(c.begin(), c.end()));
    Json& objectives = objectives_of(doc_);
    objectives.push_back(std::move(o));
    Json area = Json::object();
    area["name"] = n;
    area["objective"] = n;
    area["features"] = Json::array();
    areas_of(doc_).push_back(std::move(area));
    const LayoutItemRef ref{LayoutItemKind::Objective, objectives.size() - 1, 0};
    changed();
    return ref;
}

void LayoutEditor::remove(LayoutItemRef ref) {
    const Json* j = item_json(ref);
    if (j == nullptr) return;
    edit();
    switch (ref.kind) {
        case LayoutItemKind::Feature: {
            Json& features = features_of(areas_of(doc_)[ref.index]);
            features.erase(features.begin() + static_cast<std::ptrdiff_t>(ref.feature));
            break;
        }
        case LayoutItemKind::Area: {
            Json& areas = areas_of(doc_);
            areas.erase(areas.begin() + static_cast<std::ptrdiff_t>(ref.index));
            break;
        }
        case LayoutItemKind::Objective: {
            std::vector<std::size_t> linked = linked_areas(string_or(*j, "name", "\x01"));
            Json& areas = areas_of(doc_);
            for (auto it = linked.rbegin(); it != linked.rend(); ++it) {
                areas.erase(areas.begin() + static_cast<std::ptrdiff_t>(*it));
            }
            Json& objectives = objectives_of(doc_);
            objectives.erase(objectives.begin() + static_cast<std::ptrdiff_t>(ref.index));
            break;
        }
    }
    changed();
}

std::optional<LayoutItemRef> LayoutEditor::mirror_copy(LayoutItemRef ref) {
    const Json* j = item_json(ref);
    if (j == nullptr) return std::nullopt;
    const float w = width_in_;
    const float d = depth_in_;
    const PointIn centre{0.5f * w, 0.5f * d};
    const auto mirror_terrain = [&](Json t) {
        if (const std::optional<EditorShape> s = terrain_shape_of(t)) write_terrain_shape(t, transformed(*s, centre, 180.0f, {}));
        return t;
    };
    const auto mirror_features = [&](Json& area) {
        for (Json& f : features_of(area)) {
            f = mirror_terrain(f);
            f["name"] = with_suffix(string_or(f, "name", ""));
        }
    };
    switch (ref.kind) {
        case LayoutItemKind::Area: {
            edit();
            Json copy = mirror_terrain(*j);
            copy["name"] = with_suffix(string_or(copy, "name", ""));
            mirror_features(copy);
            Json& areas = areas_of(doc_);
            areas.push_back(std::move(copy));
            const LayoutItemRef out{LayoutItemKind::Area, areas.size() - 1, 0};
            changed();
            return out;
        }
        case LayoutItemKind::Objective: {
            edit();
            Json copy = *j;
            if (const std::optional<EditorShape> s = objective_shape_of(copy)) {
                write_objective_shape(copy, transformed(*s, centre, 180.0f, {}));
            }
            const std::string old_name = string_or(copy, "name", "\x01");
            const std::string new_name = with_suffix(string_or(copy, "name", ""));
            copy["name"] = new_name;
            std::vector<Json> areas_copy;
            for (const std::size_t i : linked_areas(old_name)) {
                Json a = areas_of(doc_)[i];
                a["objective"] = new_name;
                a["name"] = with_suffix(string_or(a, "name", ""));
                mirror_features(a);
                areas_copy.push_back(std::move(a));
            }
            Json& objectives = objectives_of(doc_);
            objectives.push_back(std::move(copy));
            for (Json& a : areas_copy) areas_of(doc_).push_back(std::move(a));
            const LayoutItemRef out{LayoutItemKind::Objective, objectives.size() - 1, 0};
            changed();
            return out;
        }
        case LayoutItemKind::Feature: {
            // Into the area that holds the mirrored feature's centre (the feature's own area excluded).
            Json copy = mirror_terrain(*j);
            const std::optional<EditorShape> s = terrain_shape_of(copy);
            if (!s) return std::nullopt;
            const PointIn at = shape_centre(*s);
            const Json& areas = areas_of(doc_);
            for (std::size_t i = 0; i < areas.size(); ++i) {
                if (i == ref.index) continue;
                const std::optional<EditorShape> as = shape(LayoutItemRef{LayoutItemKind::Area, i, 0});
                if (!as || !shape_contains(*as, at)) continue;
                edit();
                copy["name"] = with_suffix(string_or(copy, "name", ""));
                Json& features = features_of(areas_of(doc_)[i]);
                features.push_back(std::move(copy));
                const LayoutItemRef out{LayoutItemKind::Feature, i, features.size() - 1};
                changed();
                return out;
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

void LayoutEditor::set_name(LayoutItemRef ref, const std::string& new_name) {
    Json* j = item_json(ref);
    if (j == nullptr || string_or(*j, "name", "") == new_name) return;
    edit();
    if (ref.kind == LayoutItemKind::Objective) {
        const std::string old_name = string_or(*j, "name", "\x01");
        for (const std::size_t i : linked_areas(old_name)) {
            Json& a = areas_of(doc_)[i];
            a["objective"] = new_name;
            if (string_or(a, "name", "") == old_name) a["name"] = new_name;
        }
    }
    (*j)["name"] = new_name;
    changed();
}

void LayoutEditor::set_kind(LayoutItemRef ref, core::ObjectiveKind k) {
    Json* j = item_json(ref);
    if (j == nullptr || ref.kind != LayoutItemKind::Objective) return;
    edit();
    if (k == core::ObjectiveKind::Unspecified) {
        j->erase("kind");
    } else {
        (*j)["kind"] = std::string(core::objective_kind_name(k));
    }
    changed();
}

void LayoutEditor::set_category(LayoutItemRef ref, core::TerrainCategory c) {
    Json* j = item_json(ref);
    if (j == nullptr || ref.kind != LayoutItemKind::Feature) return;
    edit();
    (*j)["category"] = std::string(core::terrain_category_name(c));
    // D-087: only a dense feature has a height (5" when it had none: D-132's ruin walls).
    if (c != core::TerrainCategory::Dense) {
        j->erase("height_in");
    } else if (!j->contains("height_in")) {
        (*j)["height_in"] = 5.0;
    }
    changed();
}

void LayoutEditor::set_height(LayoutItemRef ref, float height_in) {
    Json* j = item_json(ref);
    if (j == nullptr || ref.kind != LayoutItemKind::Feature) return;
    edit();
    (*j)["height_in"] = rounded(height_in);
    changed();
}

void LayoutEditor::set_deployment_map(const std::string& path) {
    if (string_or(doc_, "deployment_map", "") == path) return;
    edit();
    doc_["deployment_map"] = path;
    changed();
}

std::optional<core::ObjectiveKind> LayoutEditor::kind(LayoutItemRef ref) const {
    const Json* j = item_json(ref);
    if (j == nullptr || ref.kind != LayoutItemKind::Objective) return std::nullopt;
    return core::objective_kind_from_name(string_or(*j, "kind", "")).value_or(core::ObjectiveKind::Unspecified);
}

std::optional<core::TerrainCategory> LayoutEditor::category(LayoutItemRef ref) const {
    const Json* j = item_json(ref);
    if (j == nullptr || ref.kind != LayoutItemKind::Feature) return std::nullopt;
    return core::terrain_category_from_name(string_or(*j, "category", ""));
}

std::optional<float> LayoutEditor::height(LayoutItemRef ref) const {
    const Json* j = item_json(ref);
    if (j == nullptr || ref.kind != LayoutItemKind::Feature || !j->contains("height_in") || !j->at("height_in").is_number()) {
        return std::nullopt;
    }
    return j->at("height_in").get<float>();
}

}  // namespace wh40k::client
