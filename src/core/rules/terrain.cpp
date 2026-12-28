#include "core/rules/terrain.hpp"

#include <algorithm>

#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/visibility.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace {

bool overlaps(const Rect& a, const Rect& b) {
    return a.min_x <= b.max_x && b.min_x <= a.max_x && a.min_y <= b.max_y && b.min_y <= a.max_y;
}

// The base's box, grown by EPS_MM (within is "at most EPS_MM apart").
Rect pose_box(const BasePose& pose) {
    const float r = circumscribed_radius(pose.base) + EPS_MM;
    return Rect{pose.position.x - r, pose.position.y - r, pose.position.x + r, pose.position.y + r};
}

std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }
std::string model_label(ModelId id) { return "model " + std::to_string(id.v); }

// 06.01: every model on the battlefield but those of the observing and observed units.
std::vector<PosedModel> model_blockers(const GameState& state, const Unit* own, const Unit& target) {
    std::vector<PosedModel> out;
    for (const Unit& u : state.units) {
        if (u.id == target.id || (own != nullptr && u.id == own->id)) continue;
        for (const Model& m : u.models) out.push_back(posed_of(m));
    }
    return out;
}

}  // namespace

bool takes_cover_and_hides(const Unit& unit, const Model& model) {
    return model_has_keyword(unit, model, "INFANTRY") || model_has_keyword(unit, model, "BEASTS") ||
           model_has_keyword(unit, model, "SWARM");
}

bool moves_through_dense(const Unit& unit, const Model& model) {
    return takes_cover_and_hides(unit, model) || model_has_keyword(unit, model, "MOBILE");
}

bool takes_cover_and_hides(const Unit& unit) {
    if (unit.attached.empty() || unit.models.empty()) {
        return has_keyword(unit, "INFANTRY") || has_keyword(unit, "BEASTS") || has_keyword(unit, "SWARM");
    }
    return std::all_of(unit.models.begin(), unit.models.end(),
                       [&unit](const Model& m) { return takes_cover_and_hides(unit, m); });
}

bool moves_through_dense(const Unit& unit) {
    if (unit.attached.empty() || unit.models.empty()) return takes_cover_and_hides(unit) || has_keyword(unit, "MOBILE");
    return std::all_of(unit.models.begin(), unit.models.end(),
                       [&unit](const Model& m) { return moves_through_dense(unit, m); });
}

bool is_obscuring(const TerrainArea& area) {
    return std::any_of(area.features.begin(), area.features.end(),
                       [](const TerrainFeature& f) { return is_solid(f.category); });
}

bool has_dense(const TerrainArea& area) {
    return std::any_of(area.features.begin(), area.features.end(),
                       [](const TerrainFeature& f) { return f.category == TerrainCategory::Dense; });
}

bool blocks_move(const TerrainFeature& feature, const Unit& unit) {
    // 13.06: other models move through dense features only where all their sections are 2" or less in height.
    return feature.category == TerrainCategory::Dense && feature.height_mm.has_value() &&
           more_than(*feature.height_mm, kDenseMoveHeightMm) && !moves_through_dense(unit);
}

bool blocks_move(const TerrainFeature& feature, const Unit& unit, const Model& model) {
    return feature.category == TerrainCategory::Dense && feature.height_mm.has_value() &&
           more_than(*feature.height_mm, kDenseMoveHeightMm) && !moves_through_dense(unit, model);
}

bool model_within_area(const BasePose& pose, const TerrainArea& area) { return within_shape(pose, area.shape); }

const TerrainFeature& feature_of(const GameState& state, FeatureRef ref) {
    return state.terrain.at(ref.area).features.at(ref.feature);
}

std::string feature_label(const TerrainFeature& feature) {
    std::string out = "'" + feature.name + "' (" + std::string(terrain_category_name(feature.category));
    if (feature.height_mm) out += ", " + format_inches(*feature.height_mm) + " tall";
    return out + ")";
}

std::optional<FeatureRef> solid_feature_under(const GameState& state, const BasePose& pose) {
    const Rect box = pose_box(pose);
    for (std::size_t a = 0; a < state.terrain.size(); ++a) {
        const std::vector<TerrainFeature>& features = state.terrain[a].features;
        for (std::size_t f = 0; f < features.size(); ++f) {
            if (!is_solid(features[f].category) || !overlaps(box, shape_bounds(features[f].shape))) continue;
            if (overlaps_shape(pose, features[f].shape)) return FeatureRef{a, f};
        }
    }
    return std::nullopt;
}

PathFeatures path_features(const GameState& state, const Unit& unit) {
    PathFeatures out;
    for (const TerrainArea& area : state.terrain) {
        for (const TerrainFeature& f : area.features) {
            if (blocks_move(f, unit)) out.uncrossable.push_back(PathFeature{&f.shape, feature_label(f)});
            if (is_solid(f.category)) out.no_end.push_back(PathFeature{&f.shape, feature_label(f)});
        }
    }
    return out;
}

PathFeatures path_features(const GameState& state, const Unit& unit, const Model& model) {
    PathFeatures out;
    for (const TerrainArea& area : state.terrain) {
        for (const TerrainFeature& f : area.features) {
            if (blocks_move(f, unit, model)) out.uncrossable.push_back(PathFeature{&f.shape, feature_label(f)});
            if (is_solid(f.category)) out.no_end.push_back(PathFeature{&f.shape, feature_label(f)});
        }
    }
    return out;
}

bool is_hidden(const GameState& state, const Unit& unit, const Model& model) {
    // 13.09: "That model has the INFANTRY/BEASTS/SWARM keyword" (D-109: the model's own).
    if (!takes_cover_and_hides(unit, model) || unit.ranged_attacks.this_turn || unit.ranged_attacks.previous_turn) {
        return false;
    }
    const BasePose pose = pose_of(model);
    return std::any_of(state.terrain.begin(), state.terrain.end(),
                       [&](const TerrainArea& a) { return has_dense(a) && model_within_area(pose, a); });
}

// ---- TerrainView ----

TerrainView::TerrainView(const GameState& state) : state_(state) {
    for (std::size_t i = 0; i < state_.terrain.size(); ++i) {
        const TerrainArea& a = state_.terrain[i];
        const std::uint32_t bit = std::uint32_t{1} << i;
        if (is_obscuring(a)) obscuring_ |= bit;
        if (has_dense(a)) dense_ |= bit;
        bounds_.push_back(shape_bounds(a.shape));
    }
}

std::uint32_t TerrainView::within_mask(const Model& model) {
    const auto it = within_.find(model.id.v);
    if (it != within_.end()) return it->second;
    std::uint32_t mask = 0;
    const BasePose pose = pose_of(model);
    const Rect box = pose_box(pose);
    for (std::size_t i = 0; i < state_.terrain.size(); ++i) {
        if (overlaps(box, bounds_[i]) && model_within_area(pose, state_.terrain[i])) mask |= std::uint32_t{1} << i;
    }
    within_.emplace(model.id.v, mask);
    return mask;
}

bool TerrainView::hidden(const Unit& unit, const Model& model) {
    if (!takes_cover_and_hides(unit, model) || unit.ranged_attacks.this_turn || unit.ranged_attacks.previous_turn) {
        return false;
    }
    return (within_mask(model) & dense_) != 0;
}

std::span<const TerrainShape* const> TerrainView::sight_blockers(std::uint32_t mask) {
    auto it = sight_.find(mask);
    if (it == sight_.end()) {
        std::vector<const TerrainShape*> out;
        for (std::size_t i = 0; i < state_.terrain.size(); ++i) {
            const std::uint32_t bit = std::uint32_t{1} << i;
            const TerrainArea& a = state_.terrain[i];
            if ((mask & bit) == 0) {
                if (obscuring_ & bit) out.push_back(&a.shape);  // 13.10
                continue;
            }
            for (const TerrainFeature& f : a.features) {
                // 13.11 (D-088): the whole footprint, in 2D. TODO(z): only the parts 3" or less from ground level.
                if (f.category == TerrainCategory::Dense) out.push_back(&f.shape);
            }
        }
        it = sight_.emplace(mask, std::move(out)).first;
    }
    return it->second;
}

std::span<const TerrainShape* const> TerrainView::cover_blockers(std::uint32_t mask) {
    auto it = cover_.find(mask);
    if (it == cover_.end()) {
        std::vector<const TerrainShape*> out;
        for (std::size_t i = 0; i < state_.terrain.size(); ++i) {
            const std::uint32_t bit = std::uint32_t{1} << i;
            const TerrainArea& a = state_.terrain[i];
            if ((mask & bit) == 0) {
                if (obscuring_ & bit) out.push_back(&a.shape);  // an intervening obscuring area
                continue;
            }
            for (const TerrainFeature& f : a.features) {
                if (is_solid(f.category)) out.push_back(&f.shape);  // an intervening Light or Dense feature
            }
        }
        it = cover_.emplace(mask, std::move(out)).first;
    }
    return it->second;
}

std::span<const TerrainShape* const> TerrainView::dense_features() {
    if (!dense_features_) {
        std::vector<const TerrainShape*> out;
        for (const TerrainArea& a : state_.terrain) {
            for (const TerrainFeature& f : a.features) {
                if (f.category == TerrainCategory::Dense) out.push_back(&f.shape);
            }
        }
        dense_features_ = std::move(out);
    }
    return *dense_features_;
}

bool TerrainView::gone_to_ground(const Model& observer, const Unit& observed_unit, const Model& observed) {
    if (!hidden(observed_unit, observed)) return false;
    const PosedModel from = posed_of(observer);
    const PosedModel to = posed_of(observed);
    if (SightMemo* memo = state_.memos.sight.get()) {
        return !memo->fully_visible(from, to, SightMemo::Past::DenseFeatures, 0, dense_features());
    }
    return !fully_visible_past(from, to, dense_features());
}

bool sees_past_models(const GameState& state, const PosedModel& observer, const PosedModel& observed,
                      std::span<const PosedModel> blockers) {
    if (SightMemo* memo = state.memos.sight.get()) return memo->line_of_sight(observer, observed, blockers, 0, {});
    return has_line_of_sight(observer, observed, blockers);
}

bool TerrainView::sees(const Model& observer, const Model& observed, std::span<const PosedModel> blockers) {
    const PosedModel from = posed_of(observer);
    const PosedModel to = posed_of(observed);
    if (empty()) return sees_past_models(state_, from, to, blockers);
    const std::uint32_t mask = within_mask(observer) | within_mask(observed);
    const std::span<const TerrainShape* const> shapes = sight_blockers(mask);
    if (SightMemo* memo = state_.memos.sight.get()) return memo->line_of_sight(from, to, blockers, mask, shapes);
    return has_line_of_sight(from, to, blockers, shapes);
}

bool TerrainView::fully_visible(const Model& observer, const Model& observed, std::uint32_t mask) {
    const PosedModel from = posed_of(observer);
    const PosedModel to = posed_of(observed);
    if (SightMemo* memo = state_.memos.sight.get()) {
        return memo->fully_visible(from, to, SightMemo::Past::CoverBlockers, mask, cover_blockers(mask));
    }
    return fully_visible_past(from, to, cover_blockers(mask));
}

float TerrainView::detection_range_mm(const Model& observer, const Unit& observed_unit, const Model& observed) {
    const float d = base_distance(pose_of(observer), pose_of(observed));
    // M162 (D-168): a record's modifier to the observed unit's detection range (Eye of Oblivion's +6"), through app
    // 02.02.01's pipeline (bounded 9"-30"), applied to 15" or to 12" while it has gone to ground.
    if (records_in_play(state_)) {
        const RecordValueEffects fx =
            record_characteristic_effects(state_, observed_unit, observed, ModifiedValue::DetectionRange);
        if (!fx.modifiers.empty()) {
            const float base = gone_to_ground(observer, observed_unit, observed) ? kDetectionRangeMm - kGoneToGroundMm
                                                                                   : kDetectionRangeMm;
            return apply_distance_modifiers(ModifiedValue::DetectionRange, base, fx.modifiers, fx.ignore).value_mm;
        }
    }
    // Gone to Ground only matters between 12" and 15"; within 12" the model is within range either way.
    if (!more_than(d, kDetectionRangeMm - kGoneToGroundMm) || more_than(d, kDetectionRangeMm)) return kDetectionRangeMm;
    return gone_to_ground(observer, observed_unit, observed) ? kDetectionRangeMm - kGoneToGroundMm : kDetectionRangeMm;
}

bool model_visible(TerrainView& view, const Model& observer, const Unit& observed_unit, const Model& observed,
                   std::span<const PosedModel> blockers) {
    // 24.24 Lone Operative (M105, D-107): not visible to enemy models more than X" from the unit.
    if (beyond_lone_operative(view.state(), observer, observed_unit)) return false;
    if (view.empty()) return view.sees(observer, observed, blockers);
    // 13.09: a hidden model can only be visible to enemy models within its detection range (15", D-009 within; 12"
    // while it has gone to ground, 13.11.01, D-093).
    if (view.hidden(observed_unit, observed) &&
        more_than(base_distance(pose_of(observer), pose_of(observed)), view.detection_range_mm(observer, observed_unit, observed))) {
        return false;
    }
    return view.sees(observer, observed, blockers);
}

namespace {

// The base's centre and `edge_points` points round it, at `reach` of the way out to its edge, for clear_sight_line.
std::vector<Position> sight_points(const Model& m, int edge_points, double reach) {
    std::vector<Position> out{m.position};
    const oval_detail::Ellipse e = oval_detail::ellipse_of(pose_of(m));
    for (int i = 0; i < edge_points; ++i) {
        double s = 0.0;
        double c = 1.0;
        oval_detail::sin_cos_deg(360.0 * i / edge_points, s, c);
        const oval_detail::Vec p = e.c + e.u * (e.a * reach * c) + e.v * (e.b * reach * s);
        out.push_back(Position{static_cast<float>(p.x), static_cast<float>(p.y), 0.0f});
    }
    return out;
}

// The clear line between a point of `observer` and one of `m` that is nearest to centre to centre.
std::optional<SightLine> clear_line_between(const Model& observer, const Model& m, std::span<const PosedModel> blockers,
                                            std::span<const TerrainShape* const> terrain, int edge_points, double reach) {
    std::vector<SightLine> lines;
    const std::vector<Position> ends = sight_points(m, edge_points, reach);
    for (const Position& from : sight_points(observer, edge_points, reach)) {
        for (const Position& to : ends) lines.push_back(SightLine{from, to});
    }
    const auto off_centre = [&observer, &m](const SightLine& l) {
        return centre_distance(l.from, observer.position) + centre_distance(l.to, m.position);
    };
    std::stable_sort(lines.begin(), lines.end(), [&off_centre](const SightLine& a, const SightLine& b) {
        return off_centre(a) < off_centre(b);
    });
    std::vector<SightSegment> segments;
    for (const SightLine& l : lines) segments.push_back(SightSegment{l.from, l.to});
    const std::size_t clear = first_clear_segment(segments, blockers, terrain);
    return clear < lines.size() ? std::optional<SightLine>(lines[clear]) : std::nullopt;
}

}  // namespace

std::optional<SightLine> clear_sight_line(const GameState& state, const Model& observer, const Unit& target) {
    const std::vector<PosedModel> blockers = model_blockers(state, find_unit_of_model(state, observer.id), target);
    TerrainView view(state);
    std::vector<const Model*> models;
    for (const Model& m : target.models) models.push_back(&m);
    std::stable_sort(models.begin(), models.end(), [&observer](const Model* a, const Model* b) {
        return centre_distance(observer.position, a->position) < centre_distance(observer.position, b->position);
    });
    std::erase_if(models, [&](const Model* m) { return !model_visible(view, observer, target, *m, blockers); });
    // A few points a little inside the edges; then, for a model seen only past the very edge of a wall, many on them.
    struct Points {
        int count;
        double reach;
    };
    for (const Points points : {Points{12, 0.95}, Points{72, 0.999}}) {
        for (const Model* m : models) {
            std::span<const TerrainShape* const> terrain;
            if (!view.empty()) terrain = view.sight_blockers(view.within_mask(observer) | view.within_mask(*m));
            if (const auto line = clear_line_between(observer, *m, blockers, terrain, points.count, points.reach)) return line;
        }
    }
    return std::nullopt;
}

VisibilityProblem visibility_problem(const GameState& state, const Model& observer, const Unit& target) {
    if (beyond_lone_operative(state, observer, target)) {  // 24.24 (M105, D-107), before any line of sight
        return {VisibilityProblemKind::LoneOperative, lone_operative_visibility_text(state, observer, target)};
    }
    const Unit* own = find_unit_of_model(state, observer.id);
    const std::vector<PosedModel> blockers = model_blockers(state, own, target);
    TerrainView view(state);
    bool all_hidden_far = !target.models.empty();
    bool line_without_terrain = false;
    const PosedModel from = posed_of(observer);
    for (const Model& m : target.models) {
        if (model_visible(view, observer, target, m, blockers)) return {};
        const bool hidden_far = !view.empty() && view.hidden(target, m) &&
                                more_than(base_distance(from.pose(), pose_of(m)), view.detection_range_mm(observer, target, m));
        if (!hidden_far) {
            all_hidden_far = false;
            if (!line_without_terrain && !view.empty()) {
                line_without_terrain = sees_past_models(state, from, posed_of(m), blockers);
            }
        }
    }
    VisibilityProblem p;
    if (all_hidden_far) {
        p.kind = VisibilityProblemKind::Hidden;
        p.text = "13.09: " + unit_label(target.id) + " is hidden (within a terrain area with a dense terrain feature, "
                 "and it made no ranged attacks this turn or last) and " + model_label(observer.id) +
                 " is not within its 15\" detection range (12\" while gone to ground, 13.11.01)";
    } else if (line_without_terrain) {
        p.kind = VisibilityProblemKind::Terrain;
        p.text = "13.10 / 13.11: every line of sight from " + model_label(observer.id) + " to " +
                 unit_label(target.id) + " crosses an obscuring terrain area or a dense terrain feature";
    } else {
        p.kind = VisibilityProblemKind::Models;
        p.text = "06.01: " + unit_label(target.id) + " is not visible to " + model_label(observer.id);
    }
    return p;
}

bool benefit_of_cover(TerrainView& view, const Model& attacker, const Unit& target) {
    if (view.empty() || target.models.empty()) return false;
    const std::uint32_t attacker_mask = view.within_mask(attacker);
    for (const Model& m : target.models) {
        const std::uint32_t mask = view.within_mask(m);
        // 13.08: "That model has the INFANTRY/BEASTS/SWARM keyword and is within a terrain area" (D-109: its own).
        if (takes_cover_and_hides(target, m) && mask != 0) continue;
        // Not fully visible due to intervening terrain (D-088).
        if (view.fully_visible(attacker, m, attacker_mask | mask)) return false;
    }
    return true;
}

bool benefit_of_cover(const GameState& state, const Model& attacker, const Unit& target) {
    TerrainView view(state);
    return benefit_of_cover(view, attacker, target);
}

bool model_meets_cover(TerrainView& view, const Model& attacker, const Unit& target, const Model& model) {
    if (view.empty()) return false;
    const std::uint32_t mask = view.within_mask(model);
    if (takes_cover_and_hides(target, model) && mask != 0) return true;
    const std::uint32_t attacker_mask = view.within_mask(attacker);
    return !view.fully_visible(attacker, model, attacker_mask | mask);
}

}  // namespace wh40k::core
