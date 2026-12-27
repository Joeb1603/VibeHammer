#include "core/state/deployment.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "core/data/formation.hpp"
#include "core/data/zone_layout.hpp"
#include "core/geometry/coherency.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/terrain.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/pre_battle.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "core/state/triggered_rules.hpp"

namespace wh40k::core {

namespace {

std::string unit_text(UnitId id) { return "unit " + std::to_string(id.v); }
std::string model_text(ModelId id) { return "model " + std::to_string(id.v); }
std::string side_text(Side s) { return s == Side::A ? "Side A" : "Side B"; }

constexpr const char* kWhere = "D-081 set-up";
// Bounding boxes are grown by this much, so float rounding can never skip a pair that really touches.
constexpr float kBoxPadMm = 0.1f;
// The scan's grid step (D-081): 1/4" for the depth behind the zone's front line and for the formation's centre.
constexpr float kScanStepMm = 0.25f * MM_PER_INCH;

// An axis-aligned box on the battlefield (mm).
struct Box {
    float min_x = 0.0f;
    float min_y = 0.0f;
    float max_x = 0.0f;
    float max_y = 0.0f;
};

Box box_of(const BasePose& p, float grow) {
    const BaseExtents e = base_extents(p.base, p.facing_deg);
    return Box{p.position.x - e.half_x_mm - grow, p.position.y - e.half_y_mm - grow, p.position.x + e.half_x_mm + grow,
               p.position.y + e.half_y_mm + grow};
}

bool boxes_meet(const Box& a, const Box& b) {
    return a.min_x <= b.max_x && b.min_x <= a.max_x && a.min_y <= b.max_y && b.min_y <= a.max_y;
}

// A box moved by (dx, dy), grown by the pad, so it still holds the base after the same move rounded in float.
Box moved_box(const Box& b, float dx, float dy) {
    return Box{b.min_x + dx - kBoxPadMm, b.min_y + dy - kBoxPadMm, b.max_x + dx + kBoxPadMm, b.max_y + dy + kBoxPadMm};
}

void grow_to(Box& into, const Box& b) {
    into.min_x = std::min(into.min_x, b.min_x);
    into.min_y = std::min(into.min_y, b.min_y);
    into.max_x = std::max(into.max_x, b.max_x);
    into.max_y = std::max(into.max_y, b.max_y);
}

// A unit on the battlefield as the set-up checks see it: its models' poses, each model's box (an enemy's grown by the
// engagement range, 03.04, so a box that doesn't meet it can neither overlap nor engage that model) and their union.
struct OnBattlefield {
    UnitId id;
    bool enemy = false;
    std::vector<BasePose> poses;
    std::vector<ModelId> models;
    std::vector<Box> boxes;
    Box reach;
    Box far;  // M110 (D-112): `reach` grown to 20.04's 8" (an enemy's), so a box that doesn't meet it is more than 8" away
};

// M88 (D-087): a Light or Dense feature, which no model may be set up on, with its box (padded).
struct SolidFeature {
    const TerrainFeature* feature = nullptr;
    Box box;
};

// The battlefield seen by `side` setting a unit up: built once per query and shared by every check of that query.
struct SetUpView {
    Side side = Side::A;
    Rect field;
    // M118 (D-120): the side's zone (a strip's box as before, or a deployment map's zone).
    RegionRef zone;
    // M106 (D-108): 24.20 Infiltrators: the opponent's deployment zone, to measure the 8" to (and 20.04's bar).
    RegionRef enemy_zone;
    // M110 (D-112): 20.04: the part of the battlefield more than 6" from every edge (nullopt when the battlefield is no
    // more than 12" across: then every point is within 6" of an edge).
    std::optional<TerrainShape> inner;
    std::vector<OnBattlefield> units;  // the units in `units` with models, in state order
    std::vector<SolidFeature> features;  // M88: empty without terrain
};

SetUpView make_view(const GameState& state, Side side) {
    SetUpView v;
    v.side = side;
    v.field = Rect{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm};
    v.zone = zone_of(state, side);
    v.enemy_zone = zone_of(state, opponent(side));
    const float e = kIngressEdgeMm;
    if (state.battlefield.width_mm > 2.0f * e && state.battlefield.depth_mm > 2.0f * e) {
        const float x1 = state.battlefield.width_mm - e;
        const float y1 = state.battlefield.depth_mm - e;
        v.inner = polygon_shape({Position{e, e, 0.0f}, Position{x1, e, 0.0f}, Position{x1, y1, 0.0f}, Position{e, y1, 0.0f}});
    }
    for (const Unit& u : state.units) {
        if (u.models.empty()) continue;
        OnBattlefield t;
        t.id = u.id;
        t.enemy = u.side != side;
        const float grow = kBoxPadMm + (t.enemy ? kEngagementRangeMm + EPS_MM : 0.0f);
        for (const Model& m : u.models) {
            t.poses.push_back(pose_of(m));
            t.models.push_back(m.id);
            t.boxes.push_back(box_of(t.poses.back(), grow));
            if (t.boxes.size() == 1) {
                t.reach = t.boxes.back();
            } else {
                grow_to(t.reach, t.boxes.back());
            }
        }
        const float more = kIngressKeepAwayMm + EPS_MM + kBoxPadMm;
        t.far = Box{t.reach.min_x - more, t.reach.min_y - more, t.reach.max_x + more, t.reach.max_y + more};
        v.units.push_back(std::move(t));
    }
    for (const TerrainArea& area : state.terrain) {
        for (const TerrainFeature& f : area.features) {
            if (!is_solid(f.category)) continue;
            const Rect r = shape_bounds(f.shape);
            v.features.push_back(SolidFeature{&f, Box{r.min_x - kBoxPadMm, r.min_y - kBoxPadMm, r.max_x + kBoxPadMm,
                                                      r.max_y + kBoxPadMm}});
        }
    }
    return v;
}

// A placed unit's bounding boxes: each model's (no growth) and their union.
struct PlacedBoxes {
    std::vector<Box> own;
    Box block;
};

PlacedBoxes boxes_of(const std::vector<PosedModel>& placed) {
    PlacedBoxes b;
    b.own.reserve(placed.size());
    for (const PosedModel& m : placed) {
        b.own.push_back(box_of(m.pose(), 0.0f));
        if (b.own.size() == 1) {
            b.block = b.own.back();
        } else {
            grow_to(b.block, b.own.back());
        }
    }
    return b;
}

// Where a unit may be set up (03.02's "All other requirements and restrictions"). D-081: wholly within its deployment
// zone (M106, D-108: or 24.20 Infiltrators' other place). M110 (D-112): an ingress move's area (20.04; 24.09 Deep
// Strike), or a Scouts unit's set-up from reserves (24.31: the zone alone).
struct Where {
    bool ingress = false;
    bool infiltrators = false;       // the zone only
    bool deep_strike = false;        // an ingress (or a disembark's ingress rules) only
    bool enemy_zone_barred = false;  // an ingress (or a disembark's ingress rules) only: before battle round 3
    // M111 (D-113): a disembark move's set-up (18.04) or an emergency disembark's (18.05): every model wholly within
    // `distance_mm` of the TRANSPORT model (`transport`); after its ingress move this turn also 20.04's rules
    // (`ingress_rules`, with deep_strike and enemy_zone_barred); engaged only with `may_engage` (Combat) or any enemy
    // (`engage_any`, an emergency with no unengaged set-up); the destroyed TRANSPORT's base still blocks (`blocks`).
    bool disembark = false;
    bool emergency = false;
    BasePose transport{};
    UnitId transport_unit{};
    ModelId transport_model{};
    float distance_mm = 0.0f;
    bool within_only = false;  // M174b (D-189, TP1): within (not wholly within) `distance_mm` of the TRANSPORT
    bool ingress_rules = false;
    std::vector<UnitId> may_engage{};
    bool engage_any = false;
    bool blocks = false;
    // M149 (D-151): app 01.02.03: a model returned to a unit on the battlefield: wholly on it, anywhere (its coherency is
    // checked against the models that started the phase there, returned_model_problem).
    bool returned = false;
    // M160 (D-166, R2 and R3): an ingress (or a disembark's ingress rules): Deep Strike's keep-away (24.09's 8", or a
    // record's smaller N"), and the enemy models no model of the unit may be set up within a record's N" of.
    float deep_strike_keep_away_mm = kIngressKeepAwayMm;
    // M204 (D-234, RS1): a plain ingress move's edge and keep-away (a record's IMPOSING ARRIVAL), 20.04's by default.
    float ingress_edge_mm = kIngressEdgeMm;
    float ingress_keep_away_mm = kIngressKeepAwayMm;
    struct Denial {
        BasePose pose;
        ModelId model;
        UnitId unit;
        float range_mm = 0.0f;
        std::uint32_t record = 0;
    };
    std::vector<Denial> denials{};
    const GameState* state = nullptr;  // for the denials' rule names
    // M168b (D-175): a rule's set-up (a place_unit step's unit, RuleResolution::placing): wholly on the battlefield;
    // each model within (or wholly within) a source's distance of one source at least; every model wholly within
    // `marker_mm` of the same one of `markers`; more than `keep_away_mm` from every enemy model; engaged only with
    // `may_engage`. The rule's name for the reasons.
    bool rule = false;
    struct Source {
        BasePose pose;
        float mm = 0.0f;
        bool wholly = false;
    };
    std::vector<Source> sources{};
    std::vector<BasePose> markers{};
    float marker_mm = 0.0f;
    float keep_away_mm = 0.0f;
    std::string rule_name{};
    Position anchor{};
    // M181b (D-199, F4): "must be set up engaged with that enemy unit" (Miraculous Saviour): this enemy unit, the only
    // one it may be engaged with.
    std::optional<UnitId> must_engage{};
    // M168b (D-175): an ingress's marker area (ArrivalRules::markers), the alternative to 20.04's (Surprise Assault).
    std::vector<BasePose> ingress_markers{};
    float ingress_marker_mm = 0.0f;
    float ingress_marker_keep_mm = 0.0f;
    // M174 (D-187, TK1): a Rapid Ingress with a token (Teleport Homer): the marker area is the only one (`required`), and
    // every model is within (not wholly within) its range of the token; the rule's name for the reason.
    bool ingress_marker_required = false;
    bool ingress_marker_wholly = true;
    std::string ingress_marker_rule{};
};

// M168b (D-175): every placed model wholly within `mm` of one of `markers` (the same one), and more than `keep_mm` from
// every enemy model.
bool marker_area_holds(const SetUpView& v, const std::vector<PosedModel>& placed, const std::vector<BasePose>& markers,
                       float mm, float keep_mm, bool wholly = true);

Where ingress_where(bool deep_strike, bool enemy_zone_barred) {
    Where w;
    w.ingress = true;
    w.deep_strike = deep_strike;
    w.enemy_zone_barred = enemy_zone_barred;
    return w;
}

// M160 (D-166, R3): the enemy models of `side`'s set-ups from Reserves no model may be set up within N" of (a record's
// "deny_set_up"); empty without records in play.
void add_denials(const GameState& state, Side side, Where& w) {
    for (const SetUpDenial& d : record_set_up_denials(state, side)) {
        const Unit* u = state.find_unit(d.unit);
        const Model* m = u == nullptr ? nullptr : find_model(*u, d.model);
        if (m == nullptr) continue;
        w.denials.push_back(Where::Denial{pose_of(*m), d.model, d.unit, d.range_mm, d.record});
    }
    if (!w.denials.empty()) w.state = &state;
}

Where infiltrators_where(bool infiltrators) {
    Where w;
    w.infiltrators = infiltrators;
    return w;
}

// M111 (D-113): the view with the destroyed TRANSPORT model of an emergency disembark still on the battlefield (18.03:
// "before removing it from the battlefield"), as a friendly model no model may be set up on.
SetUpView view_for(const GameState& state, Side side, const Where& where) {
    SetUpView v = make_view(state, side);
    if (!where.blocks) return v;
    OnBattlefield t;
    t.id = where.transport_unit;
    t.enemy = false;
    t.poses.push_back(where.transport);
    t.models.push_back(where.transport_model);
    t.boxes.push_back(box_of(where.transport, kBoxPadMm));
    t.reach = t.boxes.back();
    t.far = t.reach;
    v.units.push_back(std::move(t));
    return v;
}

// The placed unit (each model's pose, in the unit's model order; `boxes` its boxes_of) against the set-up rules of
// 03.02 / D-081. With `out`, every problem is appended in the documented order (the battlefield and the zone, models
// on models, coherency, engagement), each with the placed models at fault (M76); without it, the first problem found
// decides (the models on the battlefield are tried first, the cheapest test to fail where units stand). True when there
// is none. One function for both, so a proposal found by the scan is exactly what validation accepts.
// M106 (D-108): 24.20 Infiltrators' other place: why model `m` isn't more than 8" from the opponent's deployment zone and
// every enemy model, or nullopt.
std::optional<std::string> infiltrators_problem(const SetUpView& v, const PosedModel& m) {
    const BasePose p = m.pose();
    const std::string tail = " (Infiltrators: set it up wholly within " + side_text(v.side) +
                             "'s deployment zone, or more than 8\" from " + side_text(opponent(v.side)) +
                             "'s deployment zone and every enemy unit)";
    if (!more_than(pose_distance(v.enemy_zone, p), kInfiltratorsKeepAwayMm)) {
        return "24.20: " + model_text(m.id) + " would be within 8\" of " + side_text(opponent(v.side)) +
               "'s deployment zone" + tail;
    }
    for (const OnBattlefield& t : v.units) {
        if (!t.enemy) continue;
        for (std::size_t k = 0; k < t.poses.size(); ++k) {
            if (!more_than(base_distance(p, t.poses[k]), kInfiltratorsKeepAwayMm)) {
                return "24.20: " + model_text(m.id) + " would be within 8\" of " + model_text(t.models[k]) + " of " +
                       unit_text(t.id) + tail;
            }
        }
    }
    return std::nullopt;
}

// M160 (D-166): a record's whole number of inches, as its text says it ("12\"").
std::string whole_inches(float mm) { return std::to_string(std::lround(mm_to_inches(mm))) + "\""; }

// M110 (D-112): 20.04's area for model `m` (in the order: the 6" of the edges, the opponent's zone, the 8"): why it
// can't be set up there, or nullopt. With `deep_strike` (24.09) only the 8" applies.
std::optional<std::string> ingress_problem(const SetUpView& v, const PosedModel& m, const PlacedBoxes& boxes,
                                           const Where& where) {
    const bool deep_strike = where.deep_strike;
    const bool enemy_zone_barred = where.enemy_zone_barred;
    const BasePose p = m.pose();
    if (!deep_strike && where.ingress_edge_mm != kIngressEdgeMm) {
        // M204 (D-234, RS1): a record's wider edge (IMPOSING ARRIVAL's 8").
        const float e = where.ingress_edge_mm;
        const float w = v.field.max_x;
        const float d = v.field.max_y;
        if (w > 2.0f * e && d > 2.0f * e &&
            overlaps_shape(p, polygon_shape({Position{e, e, 0.0f}, Position{w - e, e, 0.0f}, Position{w - e, d - e, 0.0f},
                                             Position{e, d - e, 0.0f}}))) {
            return "20.04 (D-234): " + model_text(m.id) + " is not wholly within " + whole_inches(e) +
                   " of a battlefield edge";
        }
    }
    if (!deep_strike) {
        if (where.ingress_edge_mm == kIngressEdgeMm && v.inner && overlaps_shape(p, *v.inner)) {
            return "20.04: " + model_text(m.id) + " is not wholly within 6\" of a battlefield edge";
        }
        if (enemy_zone_barred && pose_within(v.enemy_zone, p)) {
            return "20.04: " + model_text(m.id) + " would be within " + side_text(opponent(v.side)) +
                   "'s deployment zone (no model is set up there before battle round 3)";
        }
    }
    // M160 (D-166, R2): Deep Strike's keep-away may be a record's smaller N" (its `far` box is 8"'s, a superset).
    const float keep = deep_strike ? where.deep_strike_keep_away_mm : where.ingress_keep_away_mm;  // M204 (D-234, RS1)
    const bool record_keep = deep_strike && keep != kIngressKeepAwayMm;
    for (const OnBattlefield& t : v.units) {
        if (!t.enemy || !boxes_meet(boxes.block, t.far)) continue;
        for (std::size_t k = 0; k < t.poses.size(); ++k) {
            if (!more_than(base_distance(p, t.poses[k]), keep)) {
                if (record_keep) {
                    return "24.09 (D-166): " + model_text(m.id) + " would be within " + whole_inches(keep) + " of " +
                           model_text(t.models[k]) + " of " + unit_text(t.id) +
                           " (a rule lets it set up anywhere more than " + whole_inches(keep) + " from every enemy unit)";
                }
                if (!deep_strike && keep != kIngressKeepAwayMm) {  // M204 (D-234, RS1): a record's keep-away
                    return "20.04 (D-234): " + model_text(m.id) + " would be within " + whole_inches(keep) + " of " +
                           model_text(t.models[k]) + " of " + unit_text(t.id);
                }
                return "20.04: " + model_text(m.id) + " would be within 8\" of " + model_text(t.models[k]) + " of " +
                       unit_text(t.id) + (deep_strike ? " (24.09: anywhere more than 8\" from every enemy unit)" : "");
            }
        }
    }
    // M160 (D-166, R3): "enemy units that are set up on the battlefield from Reserves cannot be set up within N\" of".
    for (const Where::Denial& d : where.denials) {
        if (!more_than(base_distance(p, d.pose), d.range_mm)) {
            return "20.04 (D-166): " + model_text(m.id) + " would be within " + whole_inches(d.range_mm) + " of " +
                   model_text(d.model) + " of " + unit_text(d.unit) + " (" + record_name(*where.state, d.record) +
                   ": enemy units set up from Reserves cannot be set up within " + whole_inches(d.range_mm) + ")";
        }
    }
    return std::nullopt;
}

bool check_placed(const SetUpView& v, UnitId unit, const std::vector<PosedModel>& placed, const PlacedBoxes& boxes,
                  const Where& where, std::vector<SetUpProblem>* out) {
    const bool infiltrators = where.infiltrators;
    std::vector<SetUpProblem> on_field;
    std::vector<SetUpProblem> on_models;
    std::vector<SetUpProblem> engaged;
    // 03.01 Ending a Move / D-064: not on a model already on the battlefield; 03.02 / 03.04: unengaged. Bounding boxes
    // cull the pairs that can't touch: each unit's, then each model on the battlefield against the whole placed unit,
    // then against each placed model.
    for (const OnBattlefield& t : v.units) {
        if (!boxes_meet(boxes.block, t.reach)) continue;
        std::optional<std::size_t> engaged_at;  // this enemy unit's engagement reason, once found
        for (std::size_t k = 0; k < t.poses.size(); ++k) {
            if (!boxes_meet(boxes.block, t.boxes[k])) continue;
            for (std::size_t i = 0; i < placed.size(); ++i) {
                if (!boxes_meet(boxes.own[i], t.boxes[k])) continue;
                const BasePose a = placed[i].pose();
                if (bases_overlap(a, t.poses[k])) {
                    if (out == nullptr) return false;
                    on_models.push_back(SetUpProblem{"03.01: " + model_text(placed[i].id) + " would be set up on " +
                                                         model_text(t.models[k]) + " of " + unit_text(t.id) + " (D-064)",
                                                     {placed[i].id}});
                }
                // M111 (D-113): 18.04 Combat: "Each model can be set up engaged with one or more enemy units that
                // TRANSPORT is engaged with"; 18.05 (app): engaged when no unengaged set-up can be found.
                const bool may_engage = where.engage_any || std::find(where.may_engage.begin(), where.may_engage.end(),
                                                                      t.id) != where.may_engage.end();
                if (t.enemy && !may_engage && within(base_distance(a, t.poses[k]), kEngagementRangeMm)) {
                    if (out == nullptr) return false;
                    if (!engaged_at) {
                        // The reason names the first pair found (as before M76); the models list grows below.
                        engaged_at = engaged.size();
                        engaged.push_back(SetUpProblem{"03.02: " + unit_text(unit) + " would be set up engaged with " +
                                                           unit_text(t.id) + " (03.04: " + model_text(placed[i].id) +
                                                           " within 2\" of " + model_text(t.models[k]) + ")",
                                                       {placed[i].id}});
                    } else {
                        std::vector<ModelId>& at_fault = engaged[*engaged_at].models;
                        if (std::find(at_fault.begin(), at_fault.end(), placed[i].id) == at_fault.end()) {
                            at_fault.push_back(placed[i].id);
                        }
                    }
                }
            }
        }
    }
    // M88 (D-087): not on a Light or Dense feature (03.01 Ending a Move, 13.06: ground level only in 2D).
    std::vector<SetUpProblem> on_terrain;
    for (const SolidFeature& f : v.features) {
        if (!boxes_meet(boxes.block, f.box)) continue;
        for (std::size_t i = 0; i < placed.size(); ++i) {
            if (!boxes_meet(boxes.own[i], f.box) || !overlaps_shape(placed[i].pose(), f.feature->shape)) continue;
            if (out == nullptr) return false;
            on_terrain.push_back(SetUpProblem{"D-087 / 03.01: " + model_text(placed[i].id) +
                                                  " would be set up on terrain feature " + feature_label(*f.feature),
                                              {placed[i].id}});
        }
    }
    // 03.02: on the battlefield; D-009: wholly within its own deployment zone. M106 (D-108): 24.20 Infiltrators: or,
    // with every model more than 8" from the opponent's deployment zone and every enemy unit, anywhere on it.
    if (where.returned) {
        for (const PosedModel& m : placed) {
            if (wholly_within(v.field, m.pose())) continue;
            if (out == nullptr) return false;
            on_field.push_back(SetUpProblem{"03.02: " + model_text(m.id) + " is not wholly on the battlefield", {m.id}});
        }
    } else if (where.disembark) {
        // M111 (D-113): 18.04 / 18.05 WHILE MOVING: wholly within the set-up distance of that TRANSPORT (D-009); Rapid
        // after its ingress move this turn, the rules it followed (20.04, 24.09).
        const std::string rule = where.emergency ? "18.05: " : "18.04: ";
        const std::string inches = where.distance_mm > kDisembarkSetUpMm + EPS_MM ? "6\"" : "3\"";
        for (const PosedModel& m : placed) {
            if (!wholly_within(v.field, m.pose())) {
                if (out == nullptr) return false;
                on_field.push_back(SetUpProblem{"03.02: " + model_text(m.id) + " is not wholly on the battlefield", {m.id}});
            } else if (where.within_only ? !within(base_distance(m.pose(), where.transport), where.distance_mm)
                                         : !wholly_within_of(m.pose(), where.transport, where.distance_mm)) {
                if (out == nullptr) return false;
                on_field.push_back(SetUpProblem{rule + model_text(m.id) + (where.within_only ? " is not within " : " is not wholly within ") + inches + " of " +
                                                    model_text(where.transport_model) + " of " +
                                                    unit_text(where.transport_unit) + " (its TRANSPORT)",
                                                {m.id}});
            } else if (where.ingress_rules) {
                if (auto why = ingress_problem(v, m, boxes, where)) {
                    if (out == nullptr) return false;
                    // "20.04: model 4 is ..." becomes "18.04: model 4 is ... (20.04, as its TRANSPORT's ingress move)".
                    const std::string rest = why->rfind("20.04: ", 0) == 0 ? why->substr(7) : *why;
                    on_field.push_back(SetUpProblem{"18.04: " + rest + " (20.04, as its TRANSPORT's ingress move)", {m.id}});
                }
            }
        }
    } else if (where.rule) {
        // M168b (D-175): a rule's set-up.
        const std::string tail = " (" + where.rule_name + ")";
        const bool marker_ok = where.marker_mm <= 0.0f || marker_area_holds(v, placed, where.markers, where.marker_mm, 0.0f);
        for (const PosedModel& m : placed) {
            const BasePose p = m.pose();
            std::optional<std::string> why;
            if (!wholly_within(v.field, p)) {
                why = "03.02: " + model_text(m.id) + " is not wholly on the battlefield";
            } else if (!where.sources.empty() &&
                       std::none_of(where.sources.begin(), where.sources.end(), [&p](const Where::Source& s) {
                           return s.wholly ? wholly_within_of(p, s.pose, s.mm) : within(base_distance(p, s.pose), s.mm);
                       })) {
                const Where::Source& s = where.sources.front();
                why = "D-175: " + model_text(m.id) + " is not " + (s.wholly ? "wholly within " : "within ") +
                      whole_inches(s.mm) + " of the rule's models" + tail;
            } else if (!marker_ok) {
                why = "D-175: " + model_text(m.id) + " is not wholly within " + whole_inches(where.marker_mm) +
                      " of one of its markers (every model of the unit, of the same one)" + tail;
            } else if (where.keep_away_mm > 0.0f) {
                for (const OnBattlefield& t : v.units) {
                    if (!t.enemy || why) continue;
                    for (std::size_t k = 0; k < t.poses.size(); ++k) {
                        if (more_than(base_distance(p, t.poses[k]), where.keep_away_mm)) continue;
                        why = "D-175: " + model_text(m.id) + " would be within " + whole_inches(where.keep_away_mm) +
                              " of " + model_text(t.models[k]) + " of " + unit_text(t.id) + tail;
                        break;
                    }
                }
            }
            if (!why) {
                // A unit set up from Reserves by the rule: a record's denials hold (D-166).
                for (const Where::Denial& d : where.denials) {
                    if (more_than(base_distance(p, d.pose), d.range_mm)) continue;
                    why = "20.04 (D-166): " + model_text(m.id) + " would be within " + whole_inches(d.range_mm) +
                          " of " + model_text(d.model) + " of " + unit_text(d.unit) + " (" +
                          record_name(*where.state, d.record) +
                          ": enemy units set up from Reserves cannot be set up within " + whole_inches(d.range_mm) + ")";
                    break;
                }
            }
            if (!why) continue;
            if (out == nullptr) return false;
            on_field.push_back(SetUpProblem{std::move(*why), {m.id}});
        }
        if (where.must_engage) {
            // M181b (D-199, F4): the unit engaged with that enemy unit (03.04: one of its models within Engagement Range
            // of one of the enemy unit's).
            bool engages = false;
            for (const OnBattlefield& t : v.units) {
                if (t.id != *where.must_engage) continue;
                for (const BasePose& e : t.poses) {
                    for (const PosedModel& m : placed) {
                        engages = engages || within(base_distance(m.pose(), e), kEngagementRangeMm);
                    }
                }
            }
            if (!engages) {
                if (out == nullptr) return false;
                std::vector<ModelId> ids;
                for (const PosedModel& m : placed) ids.push_back(m.id);
                on_field.push_back(SetUpProblem{"D-199: " + unit_text(unit) + " must be set up engaged with " +
                                                    unit_text(*where.must_engage) + tail,
                                                std::move(ids)});
            }
        }
    } else if (where.ingress && !where.ingress_markers.empty() &&
               (where.ingress_marker_required ||
                marker_area_holds(v, placed, where.ingress_markers, where.ingress_marker_mm, where.ingress_marker_keep_mm))) {
        // M168b (D-175): a marker's area instead of 20.04's; a record's denials still hold. M174 (D-187, TK1): with a
        // token (Teleport Homer) its area is the only one.
        if (where.ingress_marker_required &&
            !marker_area_holds(v, placed, where.ingress_markers, where.ingress_marker_mm, where.ingress_marker_keep_mm,
                               where.ingress_marker_wholly)) {
            if (out == nullptr) return false;
            std::vector<ModelId> ids;
            for (const PosedModel& m : placed) ids.push_back(m.id);
            on_field.push_back(SetUpProblem{"15.07 (D-187): every model must be set up within " +
                                                whole_inches(where.ingress_marker_mm) + " of its token and more than " +
                                                whole_inches(where.ingress_marker_keep_mm) + " from every enemy model (" +
                                                where.ingress_marker_rule + ")",
                                            std::move(ids)});
        }
        for (const PosedModel& m : placed) {
            const BasePose p = m.pose();
            std::optional<std::string> why;
            if (!wholly_within(v.field, p)) {
                why = "03.02: " + model_text(m.id) + " is not wholly on the battlefield";
            } else {
                for (const Where::Denial& d : where.denials) {
                    if (more_than(base_distance(p, d.pose), d.range_mm)) continue;
                    why = "20.04 (D-166): " + model_text(m.id) + " would be within " + whole_inches(d.range_mm) +
                          " of " + model_text(d.model) + " of " + unit_text(d.unit) + " (" +
                          record_name(*where.state, d.record) +
                          ": enemy units set up from Reserves cannot be set up within " + whole_inches(d.range_mm) + ")";
                    break;
                }
            }
            if (!why) continue;
            if (out == nullptr) return false;
            on_field.push_back(SetUpProblem{std::move(*why), {m.id}});
        }
    } else if (where.ingress) {
        for (const PosedModel& m : placed) {
            if (!wholly_within(v.field, m.pose())) {
                if (out == nullptr) return false;
                on_field.push_back(SetUpProblem{"03.02: " + model_text(m.id) + " is not wholly on the battlefield", {m.id}});
            } else if (auto why = ingress_problem(v, m, boxes, where)) {
                if (out == nullptr) return false;
                on_field.push_back(SetUpProblem{std::move(*why), {m.id}});
            }
        }
    } else if (!infiltrators) {
        for (const PosedModel& m : placed) {
            const BasePose p = m.pose();
            if (!wholly_within(v.field, p)) {
                if (out == nullptr) return false;
                on_field.push_back(SetUpProblem{"03.02: " + model_text(m.id) + " is not wholly on the battlefield", {m.id}});
            } else if (!pose_wholly_within(v.zone, p)) {
                if (out == nullptr) return false;
                on_field.push_back(SetUpProblem{"D-009: " + model_text(m.id) + " is not wholly within " +
                                                    side_text(v.side) + "'s deployment zone",
                                                {m.id}});
            }
        }
    } else {
        bool in_zone = true;
        for (const PosedModel& m : placed) {
            const BasePose p = m.pose();
            if (!wholly_within(v.field, p)) {
                if (out == nullptr) return false;
                on_field.push_back(SetUpProblem{"03.02: " + model_text(m.id) + " is not wholly on the battlefield", {m.id}});
            } else if (!pose_wholly_within(v.zone, p)) {
                in_zone = false;
            }
        }
        if (!in_zone) {
            for (const PosedModel& m : placed) {
                if (!wholly_within(v.field, m.pose())) continue;  // its own reason above
                if (auto why = infiltrators_problem(v, m)) {
                    if (out == nullptr) return false;
                    on_field.push_back(SetUpProblem{std::move(*why), {m.id}});
                }
            }
        }
    }
    // 03.01 Ending a Move / D-064: no model of the unit on another of the unit.
    std::vector<SetUpProblem> within_unit;
    for (std::size_t i = 0; i < placed.size(); ++i) {
        for (std::size_t j = i + 1; j < placed.size(); ++j) {
            if (!boxes_meet(boxes.own[i], boxes.own[j])) continue;
            if (bases_overlap(placed[i].pose(), placed[j].pose())) {
                if (out == nullptr) return false;
                within_unit.push_back(SetUpProblem{"03.01: " + model_text(placed[i].id) + " would be set up on " +
                                                       model_text(placed[j].id) + " of its own unit (D-064)",
                                                   {placed[i].id, placed[j].id}});
            }
        }
    }
    // 03.03 (by 03.01 Ending a Move and 03.02): coherency.
    std::vector<SetUpProblem> coherency;
    if (placed.size() > 1) {
        const CoherencyResult c = check_coherency(std::span<const PosedModel>(placed));
        if (!c.ok()) {
            if (out == nullptr) return false;
            for (const ModelId id : c.isolated) {
                coherency.push_back(SetUpProblem{"03.03: " + model_text(id) +
                                                     " would be more than 2\" from every other model in " + unit_text(unit),
                                                 {id}});
            }
            for (const ModelId id : c.too_far) {
                coherency.push_back(SetUpProblem{"03.03: " + model_text(id) +
                                                     " would be more than 9\" from another model in " + unit_text(unit),
                                                 {id}});
            }
        }
    }
    if (out != nullptr) {
        for (auto* list : {&on_field, &within_unit, &on_models, &on_terrain, &coherency, &engaged}) {
            out->insert(out->end(), list->begin(), list->end());
        }
    }
    return on_field.empty() && within_unit.empty() && on_models.empty() && on_terrain.empty() && coherency.empty() &&
           engaged.empty();
}

bool check_placed(const SetUpView& v, UnitId unit, const std::vector<PosedModel>& placed, const Where& where,
                  std::vector<SetUpProblem>* out) {
    return check_placed(v, unit, placed, boxes_of(placed), where, out);
}

// M168b (D-175, Codex review): whether a formation's box (x0, y0)-(x1, y1) fits within the square round one of the
// ingress markers that holds every base wholly within its range of it (the scan's cheap filter before check_placed).
bool near_ingress_marker(const Where& where, float x0, float y0, float x1, float y1, float slack) {
    for (const BasePose& k : where.ingress_markers) {
        const float r = where.ingress_marker_mm + 0.5f * std::max(k.base.diameter_mm, k.base.length_mm) + slack + EPS_MM;
        if (x0 >= k.position.x - r && x1 <= k.position.x + r && y0 >= k.position.y - r && y1 <= k.position.y + r) {
            return true;
        }
    }
    return false;
}

bool marker_area_holds(const SetUpView& v, const std::vector<PosedModel>& placed, const std::vector<BasePose>& markers,
                       float mm, float keep_mm, bool wholly) {
    const bool marker = std::any_of(markers.begin(), markers.end(), [&](const BasePose& k) {
        return std::all_of(placed.begin(), placed.end(), [&](const PosedModel& m) {
            return wholly ? wholly_within_of(m.pose(), k, mm) : within(base_distance(m.pose(), k), mm);
        });
    });
    if (!marker || keep_mm <= 0.0f) return marker;
    for (const OnBattlefield& t : v.units) {
        if (!t.enemy) continue;
        for (const BasePose& e : t.poses) {
            for (const PosedModel& m : placed) {
                if (!more_than(base_distance(m.pose(), e), keep_mm)) return false;
            }
        }
    }
    return true;
}

// Whether `side` may set up (or declare not set up) unit `id` at all. M110 (D-112): a unit in strategic reserves may be
// set up too (`reserves`: by an ingress move, or 24.31's set-up); D-081's CannotSetUp may not use one.
std::optional<std::string> unit_problem(const GameState& state, Side side, UnitId id, bool reserves = true) {
    if (const Unit* u = find_undeployed(state, id)) {
        if (u->side != side) return "03.02: " + unit_text(id) + " is not a friendly unit";
        return std::nullopt;
    }
    if (const Unit* u = find_in_reserves(state, id)) {
        if (u->side != side) return "03.02: " + unit_text(id) + " is not a friendly unit";
        if (!reserves) return "20.01: " + unit_text(id) + " is in strategic reserves, not waiting to be set up";
        return std::nullopt;
    }
    if (const EmbarkedUnit* e = find_embarked(state, id)) {
        // M111 (D-113): an embarked unit is set up by its disembark move or emergency disembark move in progress.
        if (e->unit.side != side) return "03.02: " + unit_text(id) + " is not a friendly unit";
        const DisembarkInProgress* d = current_disembark(state);
        if (d == nullptr || d->unit != id || !reserves) {
            return "18.03: " + unit_text(id) + " is embarked within a TRANSPORT: it is set up by a disembark move";
        }
        return std::nullopt;
    }
    if (const Unit* u = state.find_unit(id)) {
        if (u->side != side) return "03.02: " + unit_text(id) + " is not a friendly unit";
        if (is_destroyed(*u)) return "D-081: " + unit_text(id) + " could not be set up and counts as destroyed";
        return "03.02: " + unit_text(id) + " has already been set up";
    }
    return "03.02: " + unit_text(id) + " does not exist";
}

float stored_facing(const Base& base, float facing_deg) {
    return base.shape == BaseShape::Round ? 0.0f : footprint_facing_deg(facing_deg);  // D-074
}

// A light copy of the unit's models for placing formations: ids, type names and bases only (no weapons).
std::vector<Model> formation_models(const Unit& u) {
    std::vector<Model> out(u.models.size());
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        out[i].id = u.models[i].id;
        out[i].type_name = u.models[i].type_name;
        out[i].base = u.models[i].base;
    }
    return out;
}

std::vector<PosedModel> posed(const std::vector<Model>& models) {
    std::vector<PosedModel> out;
    out.reserve(models.size());
    for (const Model& m : models) out.push_back(posed_of(m));
    return out;
}

action::DeployUnit action_of(UnitId unit, const std::vector<PosedModel>& placed) {
    action::DeployUnit a{unit, {}};
    a.models.reserve(placed.size());
    for (const PosedModel& m : placed) a.models.push_back(ModelPlacement{m.id, m.position, m.facing_deg});
    return a;
}

// Everything a proposal for one of `side`'s units needs, worked out once: the view of the battlefield and the
// auto-layout of the side's units in id order (set up and not; units destroyed have no models and are left out).
struct Planner {
    const GameState* state = nullptr;
    Side side = Side::A;
    DeploymentZone zone;
    // M118 (D-120): on a deployment map, the side's battlefield edge (the scan's frame); no zone strip, no layout.
    bool map = false;
    BattlefieldEdge edge = BattlefieldEdge::South;
    SetUpView view;
    std::vector<UnitId> army;     // the layout's units, in id order
    std::optional<ZoneLayout> layout;  // nullopt for an east or west zone (no formation can be placed there)
};

Planner make_planner(const GameState& state, Side side) {
    Planner p;
    p.state = &state;
    p.side = side;
    p.view = make_view(state, side);
    if (state.deployment_map) {
        p.map = true;
        p.edge = battlefield_edge_of(state, side);
        return p;
    }
    p.zone = state.side(side).deployment_zone.value();
    if (p.zone.edge != BattlefieldEdge::South && p.zone.edge != BattlefieldEdge::North) return p;
    std::vector<const Unit*> units;
    for (const Unit& u : state.units) {
        if (u.side == side && !u.models.empty()) units.push_back(&u);
    }
    for (const Unit& u : state.undeployed) {
        if (u.side == side && !u.models.empty()) units.push_back(&u);
    }
    std::stable_sort(units.begin(), units.end(), [](const Unit* a, const Unit* b) { return a->id < b->id; });
    std::vector<std::vector<Base>> bases;
    for (const Unit* u : units) {
        p.army.push_back(u->id);
        bases.emplace_back();
        for (const Model& m : u->models) bases.back().push_back(m.base);
    }
    p.layout = layout_zone(bases, state.battlefield, p.zone);
    return p;
}

// The scan (D-081): ranks from the fewest coherent ones that fit the zone upward; for each, the depth behind the zone's
// front line from 0 in 1/4" steps; for each depth, the formation's centre from the battlefield's middle outward in
// 1/4" steps, west before east. The first legal spot wins.
std::optional<action::DeployUnit> scan(const Planner& p, const Unit& u, const Where& where) {
    const Battlefield& field = p.state->battlefield;
    const bool infiltrators = where.infiltrators;  // M106 (D-108): 24.20
    std::vector<Model> models = formation_models(u);
    std::vector<Base> bases;
    for (const Model& m : models) bases.push_back(m.base);
    const float inward = p.zone.edge == BattlefieldEdge::South ? -1.0f : 1.0f;  // towards the owning side's edge
    const float middle = field.width_mm * 0.5f;
    std::vector<PosedModel> candidate(models.size());
    const std::size_t n = models.size();
    std::size_t last_per_rank = 0;
    for (int r = 1; r <= static_cast<int>(n); ++r) {
        // Ranks that put as many models in each rank as the last count tried give the same formation (place_formation
        // fills ceil(n / ranks) a rank), so the same candidates: skipping them changes no result.
        const std::size_t per_rank = (n + static_cast<std::size_t>(r) - 1) / static_cast<std::size_t>(r);
        if (per_rank == last_per_rank) continue;
        last_per_rank = per_rank;
        const FormationBlock block = formation_block(bases, r, field, p.zone);
        if (!block.coherent || !block_fits_zone(block, field, p.zone)) continue;
        // The formation at centre 0 and depth 0; each candidate is it moved by (centre, depth), its boxes too.
        place_formation(models, slot_formation(LayoutSlot{r, 0.0f, 0.0f}), field, p.zone, kWhere);
        const std::vector<PosedModel> pattern = posed(models);
        const PlacedBoxes pattern_boxes = boxes_of(pattern);
        PlacedBoxes boxes = pattern_boxes;
        // M106 (D-108): after the zone's depths, an Infiltrators unit goes on past the zone's front line (negative
        // depths, towards the opponent) while the formation's front is on the battlefield.
        bool past_front = false;
        for (int k = 0;; ++k) {
            float depth = static_cast<float>(k) * kScanStepMm;
            if (!past_front && depth + block.depth_mm > p.zone.depth_mm + EPS_MM) {
                if (!infiltrators) break;
                past_front = true;
                k = 1;
            }
            if (past_front) {
                depth = -static_cast<float>(k) * kScanStepMm;
                const float dy_front = inward * depth;
                const bool off = inward < 0.0f ? pattern_boxes.block.max_y + dy_front - kBoxPadMm > field.depth_mm + EPS_MM
                                               : pattern_boxes.block.min_y + dy_front + kBoxPadMm < -EPS_MM;
                if (off) break;
            }
            bool west_open = true;
            bool east_open = true;
            for (int step = 0; west_open || east_open; ++step) {
                // 0, -1, +1, -2, +2, ...: the middle, then west before east.
                const int offset = step == 0 ? 0 : (step % 2 == 1 ? -(step + 1) / 2 : step / 2);
                if (step > 0 && ((offset < 0 && !west_open) || (offset > 0 && !east_open))) continue;
                const float centre = middle + static_cast<float>(offset) * kScanStepMm;
                if (centre + block.min_x_mm < -EPS_MM || centre + block.max_x_mm > field.width_mm + EPS_MM) {
                    // Off the battlefield: every centre further out on this side is too (the middle closes neither).
                    if (offset < 0) west_open = false;
                    if (offset > 0) east_open = false;
                    continue;
                }
                const float dx = centre;
                const float dy = inward * depth;
                for (std::size_t i = 0; i < pattern.size(); ++i) {
                    candidate[i] = pattern[i];
                    candidate[i].position.x = pattern[i].position.x + dx;
                    candidate[i].position.y = pattern[i].position.y + dy;
                    boxes.own[i] = moved_box(pattern_boxes.own[i], dx, dy);
                }
                boxes.block = moved_box(pattern_boxes.block, dx, dy);
                if (check_placed(p.view, u.id, candidate, boxes, where, nullptr)) return action_of(u.id, candidate);
            }
        }
    }
    return std::nullopt;
}

// M118 (D-120): the scan on a deployment map, in the zone's own frame: local (s, t), s along the side's battlefield edge
// and t the depth from it. The formation is D-081's (ranks parallel to the edge, gap 0), placed in a pseudo south zone
// as scan_near's, then mapped onto the battlefield: north reflects t, west and east swap the axes (an oval then at
// facing 90). For each rank count (the fewest coherent first, as D-081's), the formation's front from the front of the
// zone's box back towards the edge in 1/4" steps (24.20 Infiltrators: then on past it while the front is on the
// battlefield), and for each the centre from the box's middle outward in 1/4" steps, the lower s first. The first legal
// spot (check_placed) wins. M144 (D-146): an all-oval unit with no spot is scanned again turned along the edge.
struct MapFrame {
    BattlefieldEdge edge = BattlefieldEdge::South;
    float width_mm = 0.0f;  // the battlefield's
    float depth_mm = 0.0f;
    [[nodiscard]] bool swapped() const { return edge == BattlefieldEdge::West || edge == BattlefieldEdge::East; }
    // The battlefield in the local frame (s across, t deep).
    [[nodiscard]] Battlefield local_field() const {
        return swapped() ? Battlefield{depth_mm, width_mm} : Battlefield{width_mm, depth_mm};
    }
    [[nodiscard]] Position world(float s, float t) const {
        switch (edge) {
            case BattlefieldEdge::South: return Position{s, t, 0.0f};
            case BattlefieldEdge::North: return Position{s, depth_mm - t, 0.0f};
            case BattlefieldEdge::West: return Position{t, s, 0.0f};
            case BattlefieldEdge::East: return Position{width_mm - t, s, 0.0f};
        }
        return Position{s, t, 0.0f};
    }
    // The world move of a local move (ds, dt).
    void delta(float ds, float dt, float& dx, float& dy) const {
        switch (edge) {
            case BattlefieldEdge::South: dx = ds; dy = dt; return;
            case BattlefieldEdge::North: dx = ds; dy = -dt; return;
            case BattlefieldEdge::West: dx = dt; dy = ds; return;
            case BattlefieldEdge::East: dx = -dt; dy = ds; return;
        }
    }
    // A world box in the local frame: s_lo, s_hi, t_lo, t_hi.
    void local_box(const Rect& r, float& s_lo, float& s_hi, float& t_lo, float& t_hi) const {
        switch (edge) {
            case BattlefieldEdge::South: s_lo = r.min_x; s_hi = r.max_x; t_lo = r.min_y; t_hi = r.max_y; return;
            case BattlefieldEdge::North:
                s_lo = r.min_x; s_hi = r.max_x; t_lo = depth_mm - r.max_y; t_hi = depth_mm - r.min_y; return;
            case BattlefieldEdge::West: s_lo = r.min_y; s_hi = r.max_y; t_lo = r.min_x; t_hi = r.max_x; return;
            case BattlefieldEdge::East:
                s_lo = r.min_y; s_hi = r.max_y; t_lo = width_mm - r.max_x; t_hi = width_mm - r.min_x; return;
        }
    }
};

// The world facing of an oval at local facing `local_deg` (a facing is a direction modulo 180, D-074): north reflects t,
// west swaps the axes (90 - f), east swaps and reflects (f + 90).
float world_facing(const MapFrame& frame, float local_deg) {
    if (local_deg == 0.0f) return frame.swapped() ? 90.0f : 0.0f;  // the first pass, exactly as before M144
    switch (frame.edge) {
        case BattlefieldEdge::South: return footprint_facing_deg(local_deg);
        case BattlefieldEdge::North: return footprint_facing_deg(-local_deg);
        case BattlefieldEdge::West: return footprint_facing_deg(90.0f - local_deg);
        case BattlefieldEdge::East: return footprint_facing_deg(local_deg + 90.0f);
    }
    return footprint_facing_deg(local_deg);
}

std::optional<action::DeployUnit> scan_map_at(const Planner& p, const Unit& u, const Where& where, float local_facing) {
    const MapFrame frame{p.edge, p.state->battlefield.width_mm, p.state->battlefield.depth_mm};
    const Battlefield local = frame.local_field();
    const DeploymentZone pseudo{BattlefieldEdge::South, local.depth_mm};  // the formation's shape only
    const bool infiltrators = where.infiltrators;  // M106 (D-108): 24.20
    float s_lo = 0.0f;
    float s_hi = 0.0f;
    float t_lo = 0.0f;
    float t_hi = 0.0f;
    frame.local_box(p.view.zone.rect, s_lo, s_hi, t_lo, t_hi);
    std::vector<Model> models = formation_models(u);
    std::vector<Base> bases;
    for (const Model& m : models) bases.push_back(m.base);
    const float facing = world_facing(frame, local_facing);  // 0 locally: 90 on west and east, 0 on north and south
    Formation formation = slot_formation(LayoutSlot{1, 0.0f, 0.0f});
    formation.raw_facing_deg = local_facing;
    std::vector<PosedModel> candidate(models.size());
    const std::size_t n = models.size();
    std::size_t last_per_rank = 0;
    for (int r = 1; r <= static_cast<int>(n); ++r) {
        const std::size_t per_rank = (n + static_cast<std::size_t>(r) - 1) / static_cast<std::size_t>(r);
        if (per_rank == last_per_rank) continue;
        last_per_rank = per_rank;
        const FormationBlock block = formation_block(bases, r, local, pseudo, local_facing);
        if (!block.coherent || block.width_mm() > s_hi - s_lo + EPS_MM || block.depth_mm > t_hi - t_lo + EPS_MM) continue;
        // The formation at centre 0 with its front rank on the pseudo zone's front line (local t = local depth).
        formation.ranks = r;
        place_formation(models, formation, local, pseudo, kWhere);
        std::vector<PosedModel> pattern;
        pattern.reserve(n);
        for (const Model& m : models) {
            pattern.push_back(PosedModel{m.id, frame.world(m.position.x, m.position.y), m.base,
                                         stored_facing(m.base, m.base.shape == BaseShape::Round ? 0.0f : facing)});
        }
        const PlacedBoxes pattern_boxes = boxes_of(pattern);
        PlacedBoxes boxes = pattern_boxes;
        const auto try_at = [&](float s_centre, float t_front) {
            float dx = 0.0f;
            float dy = 0.0f;
            frame.delta(s_centre, t_front - local.depth_mm, dx, dy);
            for (std::size_t i = 0; i < pattern.size(); ++i) {
                candidate[i] = pattern[i];
                candidate[i].position.x = pattern[i].position.x + dx;
                candidate[i].position.y = pattern[i].position.y + dy;
                boxes.own[i] = moved_box(pattern_boxes.own[i], dx, dy);
            }
            boxes.block = moved_box(pattern_boxes.block, dx, dy);
            return check_placed(p.view, u.id, candidate, boxes, where, nullptr);
        };
        // The centres from the middle of [lo, hi] outward, the lower first, while the formation stays within them.
        const auto scan_row = [&](float t_front, float lo, float hi) -> bool {
            const float middle = 0.5f * (lo + hi);
            bool low_open = true;
            bool high_open = true;
            for (int step = 0; low_open || high_open; ++step) {
                const int offset = step == 0 ? 0 : (step % 2 == 1 ? -(step + 1) / 2 : step / 2);
                if (step > 0 && ((offset < 0 && !low_open) || (offset > 0 && !high_open))) continue;
                const float centre = middle + static_cast<float>(offset) * kScanStepMm;
                if (centre + block.min_x_mm < lo - EPS_MM || centre + block.max_x_mm > hi + EPS_MM) {
                    if (offset <= 0) low_open = false;
                    if (offset >= 0) high_open = false;
                    continue;
                }
                if (try_at(centre, t_front)) return true;
            }
            return false;
        };
        for (int k = 0;; ++k) {
            const float t_front = t_hi - static_cast<float>(k) * kScanStepMm;
            if (t_front - block.depth_mm < t_lo - EPS_MM) break;
            if (scan_row(t_front, s_lo, s_hi)) return action_of(u.id, candidate);
        }
        if (infiltrators) {
            for (int k = 1;; ++k) {
                const float t_front = t_hi + static_cast<float>(k) * kScanStepMm;
                if (t_front > local.depth_mm + EPS_MM) break;
                if (scan_row(t_front, 0.0f, local.width_mm)) return action_of(u.id, candidate);
            }
        }
    }
    return std::nullopt;
}

// M144 (D-146): the scan with the formation's facing (each oval's length across the edge, D-074's facing 0), then, for a
// unit whose bases are all oval and only when that finds no spot, with each oval turned along the edge (local facing
// 90): a Warhound Titan (280 x 200 mm) fits Sweeping Engagement's 8"-deep strip only that way. A unit with a round base
// keeps the one facing (a round base has no facing, D-074 part 2), and every spot the first pass finds is as before.
std::optional<action::DeployUnit> scan_map(const Planner& p, const Unit& u, const Where& where) {
    if (auto found = scan_map_at(p, u, where, 0.0f)) return found;
    const bool all_oval = std::all_of(u.models.begin(), u.models.end(),
                                      [](const Model& m) { return m.base.shape == BaseShape::Oval; });
    if (!all_oval) return std::nullopt;
    return scan_map_at(p, u, where, 90.0f);
}

std::optional<action::DeployUnit> propose(const Planner& p, const Unit& u, const Where& where) {
    if (p.map) return u.models.empty() ? std::nullopt : scan_map(p, u, where);  // M118 (D-120): no slots on a map
    if (!p.layout || u.models.empty()) return std::nullopt;  // east or west zone: no formation can be placed
    // 1. The unit's auto-layout slot, placed exactly as the scenario loader places a formation (D-079).
    if (p.layout->fits()) {
        const auto at = std::find(p.army.begin(), p.army.end(), u.id);
        if (at != p.army.end()) {
            std::vector<Model> models = formation_models(u);
            place_formation(models, slot_formation(p.layout->slots[static_cast<std::size_t>(at - p.army.begin())]),
                            p.state->battlefield, p.zone, kWhere);
            const std::vector<PosedModel> placed = posed(models);
            if (check_placed(p.view, u.id, placed, where, nullptr)) return action_of(u.id, placed);
        }
    }
    // 2. The scan.
    return scan(p, u, where);
}

// M110 (D-112): the set-up rules for `u`, from where it is: waiting to be set up (D-081, with 24.20), or in strategic
// reserves: in the Resolve Pre-battle Abilities step 24.31's zone alone, otherwise 20.04's ingress (24.09 Deep Strike).
// M111 (D-113): an embarked unit disembarking now (current_disembark): 18.04's or 18.05's rules.
Where disembark_where(const GameState& state, const DisembarkInProgress& d, bool engage_any) {
    Where w;
    w.disembark = true;
    w.emergency = d.mode == DisembarkMode::Emergency;
    w.transport_unit = d.transport;
    // M174b (D-189, TP1): app 18.06 Assault and 18.07 Shock Disembark: 3" too.
    w.distance_mm = d.mode == DisembarkMode::Combat      ? kCombatDisembarkSetUpMm
                    : d.mode == DisembarkMode::Emergency ? kEmergencyDisembarkSetUpMm
                                                         : kDisembarkSetUpMm;
    // M174b (D-189, TP1): "can be set up within the set-up distance ... instead of wholly within" (Aggressive
    // Disembarkation), a record holding for the disembarking unit.
    if (!w.emergency && records_in_play(state)) {
        if (const EmbarkedUnit* e = find_embarked(state, d.unit)) w.within_only = record_disembark_within(state, e->unit);
    }
    const Unit* t = state.find_unit(d.transport);
    if (w.emergency) {
        const Model& m = d.transport_model.value();
        w.transport = pose_of(m);
        w.transport_model = m.id;
        w.blocks = true;
        w.engage_any = engage_any;
    } else if (t != nullptr && !t->models.empty()) {
        w.transport = pose_of(t->models.front());
        w.transport_model = t->models.front().id;
        if (d.mode == DisembarkMode::Combat) w.may_engage = engaged_enemy_units(state, *t);
        // M168b (D-175): an arrival disembark follows the ingress move's rules too, in the opponent's turn.
        // M174b (D-189, TP1): or an Assault Disembark as it arrives (Drop Pod Assault).
        if ((d.mode == DisembarkMode::Rapid || (d.mode == DisembarkMode::Assault && records_in_play(state))) &&
            (made_ingress_move_this_phase(state, *t) || d.arrival)) {
            w.ingress_rules = true;
            w.deep_strike = has_deep_strike(*t);  // the rules the TRANSPORT followed (24.09)
            w.enemy_zone_barred = ingress_bars_enemy_zone(state);
            if (records_in_play(state)) {
                // M160 (D-166, R2 and R3): the TRANSPORT's arrival rules (its record's round and keep-away), and the
                // denials (own decision: its units arrive from Reserves with it).
                const ArrivalRules r = arrival_rules(state, *t);
                w.enemy_zone_barred = r.enemy_zone_barred;
                w.deep_strike_keep_away_mm = r.deep_strike_keep_away_mm;
                w.ingress_edge_mm = r.edge_mm;  // M204 (D-234, RS1)
                w.ingress_keep_away_mm = r.keep_away_mm;
                add_denials(state, t->side, w);
            }
        }
    }
    return w;
}

// M168b (D-175): the running place_unit step setting `u` up, or nullptr.
const RecordPlaceUnit* placing_step(const GameState& state, UnitId u) {
    if (!state.flow.rule_running || state.flow.rule_running->placing != u || !state.army_rules) return nullptr;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = state.army_rules->records.at(res.rule.record).effects.at(res.rule.effect);
    if (res.step >= e.steps.size()) return nullptr;
    return std::get_if<RecordPlaceUnit>(&e.steps[res.step]);
}

// M168b (D-175): a place_unit step's area (RecordPlaceUnit), measured from the rule's models as they stand.
Where rule_where(const GameState& state, const RecordPlaceUnit& p) {
    const RuleResolution& res = *state.flow.rule_running;
    Where w;
    w.rule = true;
    w.rule_name = record_name(state, res.rule.record);
    const Unit* source = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    const auto add_sources = [&](float mm, bool wholly, bool models_only) {
        if (source == nullptr || source->id == res.placing) return;
        for (const Model& m : source->models) {
            if (models_only && !res.rule.models.empty() &&
                std::find(res.rule.models.begin(), res.rule.models.end(), m.id) == res.rule.models.end()) {
                continue;
            }
            w.sources.push_back(Where::Source{pose_of(m), mm, wholly});
        }
    };
    if (p.within_in > 0) add_sources(inches_to_mm(static_cast<float>(p.within_in)), false, true);
    if (p.wholly_within_in > 0) add_sources(inches_to_mm(static_cast<float>(p.wholly_within_in)), true, p.of_model);
    if (!p.marker.empty()) {
        for (std::uint32_t k = 0; k < state.markers.size(); ++k) {
            const RuleMarker& m = state.markers[k];
            if (m.side != res.rule.side || m.name != p.marker) continue;
            if (p.other_marker &&
                std::find(res.markers_before.begin(), res.markers_before.end(), k) != res.markers_before.end()) {
                continue;
            }
            w.markers.push_back(BasePose{m.position, Base{BaseShape::Round, m.diameter_mm, 0.0f}, 0.0f});
        }
        w.marker_mm = inches_to_mm(static_cast<float>(p.marker_in));
    }
    if (p.more_than_in > 0) w.keep_away_mm = inches_to_mm(static_cast<float>(p.more_than_in));
    if (p.engage_trigger && res.rule.about) w.may_engage.push_back(*res.rule.about);
    if (p.at_destroyed) w.may_engage = res.engage;
    if (p.engage_selected && !res.selected.empty()) {  // M181b (D-199, F4)
        w.may_engage = {res.selected.front()};
        w.must_engage = res.selected.front();
    }
    // A unit set up from Reserves by the rule (as rule_set_up fires its set_up trigger): a record's denials hold
    // (D-166: "enemy units that are set up on the battlefield from Reserves cannot be set up within N\"").
    if (p.what == PlaceWhat::Subject && !p.again && !p.attach && res.placing) {
        if (const Unit* placed = find_undeployed(state, *res.placing)) add_denials(state, placed->side, w);
    }
    // The scan's anchor: where the destroyed model was, the first source or marker, else the battlefield's centre.
    w.anchor = Position{0.5f * state.battlefield.width_mm, 0.5f * state.battlefield.depth_mm, 0.0f};
    if (res.destroyed_at) {
        w.anchor = res.destroyed_at->position;
    } else if (const Unit* e = w.must_engage ? state.find_unit(*w.must_engage) : nullptr; e != nullptr && !e->models.empty()) {
        w.anchor = e->models.front().position;  // M181b (D-199, F4): beside the enemy unit it must engage
    } else if (!w.sources.empty()) {
        w.anchor = w.sources.front().pose.position;
    } else if (!w.markers.empty()) {
        w.anchor = w.markers.front().position;
    }
    return w;
}

// M174 (D-187, TK1): Rapid Ingress with a token (Teleport Homer): every model within the cost change's N" of the unit's
// own token and more than its M" from every enemy model, instead of 20.04's area (own decision: the edges, 20.04's 9" and
// the opponent's zone don't apply; a record's denials still do).
void token_where(const GameState& state, const Unit& u, Where& w) {
    const RecordEffect& e = record_effect(state, *state.flow.ingress_marker);
    w.ingress_markers.clear();
    for (const RuleMarker& m : state.markers) {
        if (m.name != e.cost_marker || m.side != u.side || m.unit != u.id) continue;
        w.ingress_markers.push_back(BasePose{m.position, Base{BaseShape::Round, m.diameter_mm, 0.0f}, 0.0f});
    }
    w.ingress_marker_mm = static_cast<float>(e.cost_marker_in) * MM_PER_INCH;
    w.ingress_marker_keep_mm = static_cast<float>(e.cost_marker_more_than_in) * MM_PER_INCH;
    w.ingress_marker_required = true;
    w.ingress_marker_wholly = false;
    w.ingress_marker_rule = record_name(state, state.flow.ingress_marker->record);
}

Where where_for(const GameState& state, const Unit& u) {
    if (const RecordPlaceUnit* p = placing_step(state, u.id)) return rule_where(state, *p);  // M168b (D-175)
    if (find_in_reserves(state, u.id) != nullptr) {
        if (state.flow.stage == Stage::PreBattle) return Where{};
        if (!records_in_play(state)) return ingress_where(has_deep_strike(u), ingress_bars_enemy_zone(state));
        // M160 (D-166, R2 and R3): the unit's arrival rules and the enemy's denials.
        const ArrivalRules r = arrival_rules(state, u);
        Where w = ingress_where(has_deep_strike(u), r.enemy_zone_barred);
        w.deep_strike_keep_away_mm = r.deep_strike_keep_away_mm;
        w.ingress_edge_mm = r.edge_mm;  // M204 (D-234, RS1)
        w.ingress_keep_away_mm = r.keep_away_mm;
        w.ingress_markers = r.markers;  // M168b (D-175)
        w.ingress_marker_mm = r.marker_mm;
        w.ingress_marker_keep_mm = r.marker_keep_away_mm;
        if (state.flow.ingress_marker && state.flow.ingress == u.id) token_where(state, u, w);  // M174 (D-187, TK1)
        add_denials(state, u.side, w);
        return w;
    }
    return infiltrators_where(has_infiltrators(u));
}

// M110 (D-112): the unit waiting to be set up or in strategic reserves with this id, or nullptr.
const Unit* find_to_set_up(const GameState& state, UnitId id) {
    if (const Unit* u = find_undeployed(state, id)) return u;
    if (const EmbarkedUnit* e = find_embarked(state, id)) return &e->unit;  // M111 (D-113): disembarking
    return find_in_reserves(state, id);
}

// M110 (D-112): the scan towards a point (propose_set_up_near): for each rank count (the fewest coherent first, as
// D-081's), the formation's box on a 1/2" grid wholly on the battlefield (within one of the 6" strips along the edges for
// an ingress without Deep Strike; within the zone for 24.31's set-up; clear of the opponent's zone while it is barred),
// nearest `anchor` first (its centre to the anchor; ties by y, then x). The first legal spot wins.
constexpr float kNearStepMm = 0.5f * MM_PER_INCH;

// M111 (D-113): the part of the battlefield a disembarking model can stand on: the TRANSPORT model's box grown by the
// set-up distance, clipped to the battlefield.
Rect disembark_rect(const Battlefield& field, const Where& where) {
    const BaseExtents e = base_extents(where.transport.base, where.transport.facing_deg);
    const float grow = where.distance_mm + kBoxPadMm;
    return Rect{std::max(0.0f, where.transport.position.x - e.half_x_mm - grow),
                std::max(0.0f, where.transport.position.y - e.half_y_mm - grow),
                std::min(field.width_mm, where.transport.position.x + e.half_x_mm + grow),
                std::min(field.depth_mm, where.transport.position.y + e.half_y_mm + grow)};
}

std::vector<float> grid_from(float lo, float hi) {
    std::vector<float> out;
    if (hi < lo - EPS_MM) return out;
    for (int k = 0;; ++k) {
        const float x = lo + static_cast<float>(k) * kNearStepMm;
        if (x > hi + EPS_MM) break;
        out.push_back(x);
    }
    if (out.empty() || out.back() < hi - EPS_MM) out.push_back(hi);  // the far edge too
    return out;
}

std::optional<action::DeployUnit> scan_near(const GameState& state, const SetUpView& view, const Unit& u,
                                            const Where& where, const Position& anchor) {
    const Battlefield& field = state.battlefield;
    std::vector<Model> models = formation_models(u);
    std::vector<Base> bases;
    for (const Model& m : models) bases.push_back(m.base);
    const DeploymentZone pseudo{BattlefieldEdge::South, field.depth_mm};  // the formation's shape only
    // M118 (D-120): a strip's box, or a map zone's bounds (the exact checks are check_placed's).
    const Rect zone = view.zone.rect;
    const Rect enemy = view.enemy_zone.rect;
    const bool map = view.enemy_zone.geometry != nullptr;
    const bool in_zone = !where.ingress && !where.disembark && !where.rule;  // M168b (D-175): a rule's anywhere
    float slack = 0.0f;  // M174 (D-187, TK1): within a token's range, not wholly within: a base may reach past it
    if (!where.ingress_marker_wholly) {
        for (const Base& base : bases) slack = std::max({slack, base.diameter_mm, base.length_mm});
    }
    const float e = where.ingress_edge_mm;  // 20.04's 6", or a record's wider edge (M204, D-234, RS1)
    std::vector<PosedModel> candidate(models.size());
    const std::size_t n = models.size();
    std::size_t last_per_rank = 0;
    for (int r = 1; r <= static_cast<int>(n); ++r) {
        const std::size_t per_rank = (n + static_cast<std::size_t>(r) - 1) / static_cast<std::size_t>(r);
        if (per_rank == last_per_rank) continue;
        last_per_rank = per_rank;
        const FormationBlock block = formation_block(bases, r, field, pseudo);
        if (!block.coherent) continue;
        place_formation(models, slot_formation(LayoutSlot{r, 0.0f, 0.0f}), field, pseudo, kWhere);
        const std::vector<PosedModel> pattern = posed(models);
        const PlacedBoxes pattern_boxes = boxes_of(pattern);
        const Box& b = pattern_boxes.block;
        const float w = b.max_x - b.min_x;
        const float h = b.max_y - b.min_y;
        Rect area = in_zone ? zone : Rect{0.0f, 0.0f, field.width_mm, field.depth_mm};
        if (where.disembark) area = disembark_rect(field, where);  // M111 (D-113): round the TRANSPORT
        const std::vector<float> xs = grid_from(area.min_x, area.max_x - w);
        const std::vector<float> ys = grid_from(area.min_y, area.max_y - h);
        struct Spot {
            float d2;
            float x0;
            float y0;
        };
        std::vector<Spot> spots;
        for (const float y0 : ys) {
            for (const float x0 : xs) {
                const float x1 = x0 + w;
                const float y1 = y0 + h;
                if (where.ingress && (!where.deep_strike || where.ingress_marker_required)) {
                    const bool strip = !where.ingress_marker_required &&
                                       (y1 <= e + EPS_MM || y0 >= field.depth_mm - e - EPS_MM || x1 <= e + EPS_MM ||
                                        x0 >= field.width_mm - e - EPS_MM);
                    // M168b (D-175, Codex review): or a marker's area (Surprise Assault's Tunnel Markers), which
                    // replaces 20.04's: a block wholly within its range of a marker fits the marker's box round it.
                    // M174 (D-187, TK1): a token's area is the only one, each model within (its base past the range).
                    const bool marker = !strip && near_ingress_marker(where, x0, y0, x1, y1, slack);
                    if (!strip && !marker) continue;
                    if (!marker && where.enemy_zone_barred && !map && x0 < enemy.max_x && enemy.min_x < x1 &&
                        y0 < enemy.max_y && enemy.min_y < y1) {
                        continue;
                    }
                }
                const float dx = (x0 + 0.5f * w) - anchor.x;
                const float dy = (y0 + 0.5f * h) - anchor.y;
                spots.push_back(Spot{dx * dx + dy * dy, x0, y0});
            }
        }
        std::stable_sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& c) {
            if (a.d2 != c.d2) return a.d2 < c.d2;
            if (a.y0 != c.y0) return a.y0 < c.y0;
            return a.x0 < c.x0;
        });
        PlacedBoxes boxes = pattern_boxes;
        for (const Spot& spot : spots) {
            const float dx = spot.x0 - b.min_x;
            const float dy = spot.y0 - b.min_y;
            for (std::size_t i = 0; i < pattern.size(); ++i) {
                candidate[i] = pattern[i];
                candidate[i].position.x = pattern[i].position.x + dx;
                candidate[i].position.y = pattern[i].position.y + dy;
                boxes.own[i] = moved_box(pattern_boxes.own[i], dx, dy);
            }
            boxes.block = moved_box(pattern_boxes.block, dx, dy);
            if (check_placed(view, u.id, candidate, boxes, where, nullptr)) return action_of(u.id, candidate);
        }
    }
    return std::nullopt;
}

// M111 (D-113): the engine's other way to set a disembarking unit up: its models one by one, in unit order, each at the
// first legal spot of a 1/4" grid round the TRANSPORT (its centre nearest the TRANSPORT's first; ties by y, then x) that
// is within 2" of a model already placed (03.03), at facing 0. With `partial` a model with no such spot is left out
// (18.05: it is destroyed); otherwise nullopt. The whole placement is checked at the end (check_placed).
std::optional<action::DeployUnit> place_one_by_one(const GameState& state, const SetUpView& view, const Unit& u,
                                                   const Where& where, bool partial) {
    const Rect area = disembark_rect(state.battlefield, where);
    const float step = kScanStepMm;
    struct Spot {
        float d2;
        Position at;
    };
    std::vector<Spot> spots;
    for (int iy = 0;; ++iy) {
        const float y = area.min_y + static_cast<float>(iy) * step;
        if (y > area.max_y + EPS_MM) break;
        for (int ix = 0;; ++ix) {
            const float x = area.min_x + static_cast<float>(ix) * step;
            if (x > area.max_x + EPS_MM) break;
            const float dx = x - where.transport.position.x;
            const float dy = y - where.transport.position.y;
            spots.push_back(Spot{dx * dx + dy * dy, Position{x, y, 0.0f}});
        }
    }
    std::stable_sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) {
        if (a.d2 != b.d2) return a.d2 < b.d2;
        if (a.at.y != b.at.y) return a.at.y < b.at.y;
        return a.at.x < b.at.x;
    });
    std::vector<PosedModel> placed;
    for (const Model& m : u.models) {
        bool done = false;
        for (const Spot& spot : spots) {
            const PosedModel c{m.id, spot.at, m.base, 0.0f};
            if (where.within_only ? !within(base_distance(c.pose(), where.transport), where.distance_mm)
                                  : !wholly_within_of(c.pose(), where.transport, where.distance_mm)) {
                continue;
            }
            bool clear = true;
            bool near = placed.empty();
            for (const PosedModel& p : placed) {
                const float d = base_distance(c.pose(), p.pose());
                if (bases_overlap(c.pose(), p.pose())) {
                    clear = false;
                    break;
                }
                if (within(d, kCoherencyNearMm)) near = true;
            }
            if (!clear || !near) continue;
            if (!check_placed(view, u.id, {c}, where, nullptr)) continue;
            placed.push_back(c);
            done = true;
            break;
        }
        if (!done && !partial) return std::nullopt;
    }
    if (placed.empty()) return partial ? std::optional<action::DeployUnit>(action::DeployUnit{u.id, {}}) : std::nullopt;
    if (!check_placed(view, u.id, placed, where, nullptr)) {
        return partial ? std::optional<action::DeployUnit>(action::DeployUnit{u.id, {}}) : std::nullopt;
    }
    return action_of(u.id, placed);
}

// M111 (D-113): the formation scan round the TRANSPORT, then the models one by one.
std::optional<action::DeployUnit> propose_around(const GameState& state, const Unit& u, const Where& where) {
    const SetUpView view = view_for(state, u.side, where);
    if (auto a = scan_near(state, view, u, where, where.transport.position)) return a;
    return place_one_by_one(state, view, u, where, false);
}

// An embarked unit's disembark in `mode`, as if it started now.
std::optional<DisembarkInProgress> disembark_as(const GameState& state, UnitId unit, DisembarkMode mode) {
    const EmbarkedUnit* e = find_embarked(state, unit);
    if (e == nullptr) return std::nullopt;
    DisembarkInProgress d;
    d.unit = unit;
    d.transport = e->transport;
    d.mode = mode;
    return d;
}

}  // namespace

const Unit* find_undeployed(const GameState& state, UnitId id) {
    for (const Unit& u : state.undeployed) {
        if (u.id == id) return &u;
    }
    return nullptr;
}

namespace {

// M126 (D-128): the Companion's step 8: the players take it in turns, starting with the Defender; a player who set up a
// TITANIC unit skips their next turn, so each TITANIC unit set up counts as two turns (own decision: a unit with a
// TITANIC model); the side not yet done sets up the rest.
std::optional<Side> side_to_deploy_in_pack(const GameState& state) {
    const Side defender = opponent(state.attacker.value_or(Side::A));
    const Side attacker = opponent(defender);
    const auto left = [&state](Side side) {
        return std::count_if(state.undeployed.begin(), state.undeployed.end(),
                             [side](const Unit& u) { return u.side == side; });
    };
    const auto turns = [&state](Side side) {
        long n = 0;
        for (const Unit& u : state.units) {
            if (u.side != side) continue;
            const bool titanic = std::any_of(u.models.begin(), u.models.end(),
                                             [&u](const Model& m) { return model_has_keyword(u, m, "TITANIC"); });
            n += titanic ? 2 : 1;
        }
        return n;
    };
    const auto left_defender = left(defender);
    const auto left_attacker = left(attacker);
    if (left_defender == 0 && left_attacker == 0) return std::nullopt;
    if (left_attacker == 0) return defender;
    if (left_defender == 0) return attacker;
    return turns(defender) <= turns(attacker) ? defender : attacker;
}

}  // namespace

std::optional<Side> side_to_deploy(const GameState& state) {
    if (is_mission_pack(state)) return side_to_deploy_in_pack(state);  // M126 (D-128)
    const Side first = state.first_turn;
    const Side second = opponent(first);
    const auto count = [](const std::vector<Unit>& units, Side side) {
        return std::count_if(units.begin(), units.end(), [side](const Unit& u) { return u.side == side; });
    };
    const auto left_first = count(state.undeployed, first);
    const auto left_second = count(state.undeployed, second);
    if (left_first == 0 && left_second == 0) return std::nullopt;
    if (left_second == 0) return first;  // the side not yet done sets up the rest
    if (left_first == 0) return second;
    // Both have units left: alternate, the side taking the second turn first.
    return count(state.units, second) <= count(state.units, first) ? second : first;
}

std::vector<SetUpProblem> set_up_problem_details(const GameState& state, Side side, const action::DeployUnit& a) {
    if (auto p = unit_problem(state, side, a.unit)) return {SetUpProblem{*p, {}}};
    const Unit& u = *find_to_set_up(state, a.unit);
    std::vector<SetUpProblem> out;
    // M111 (D-113): a disembarking unit's rules (18.04, 18.05); an emergency disembark may leave models out (destroyed),
    // no more than the engine's plan does, and may be engaged when the plan found no unengaged set-up.
    const DisembarkInProgress* disembark = find_embarked(state, a.unit) != nullptr ? current_disembark(state) : nullptr;
    std::optional<EmergencyPlan> plan;
    if (disembark != nullptr && disembark->mode == DisembarkMode::Emergency) plan = emergency_disembark_plan(state);
    const std::size_t may_omit = plan ? plan->max_omitted : 0;
    // 03.02: place its models: each exactly once.
    std::vector<int> placed_count(u.models.size(), 0);
    std::vector<std::size_t> index_of(a.models.size(), u.models.size());
    for (std::size_t p = 0; p < a.models.size(); ++p) {
        const ModelId id = a.models[p].model;
        std::size_t i = 0;
        while (i < u.models.size() && u.models[i].id != id) ++i;
        if (i == u.models.size()) {
            out.push_back(SetUpProblem{"03.02: " + model_text(id) + " is not a model of " + unit_text(u.id), {}});
            continue;
        }
        index_of[p] = i;
        if (++placed_count[i] == 2) out.push_back(SetUpProblem{"03.02: " + model_text(id) + " is placed more than once", {id}});
    }
    const std::size_t missing =
        static_cast<std::size_t>(std::count(placed_count.begin(), placed_count.end(), 0));
    for (std::size_t i = 0; i < u.models.size(); ++i) {
        if (placed_count[i] == 0 && missing > may_omit) {
            out.push_back(SetUpProblem{plan ? "18.05: " + model_text(u.models[i].id) + " of " + unit_text(u.id) +
                                                  " is not placed (" + std::to_string(missing) +
                                                  " models left out; the engine can set up all but " +
                                                  std::to_string(may_omit) + ", and only a model that can't be set up "
                                                  "is destroyed)"
                                            : "03.02: " + model_text(u.models[i].id) + " of " + unit_text(u.id) +
                                                  " is not placed (every model of the unit is set up)",
                                       {u.models[i].id}});
        }
    }
    for (std::size_t p = 0; p < a.models.size(); ++p) {
        if (index_of[p] == u.models.size()) continue;
        const ModelPlacement& m = a.models[p];
        const Position& at = m.position;
        if (!std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) {
            out.push_back(SetUpProblem{"03.02: " + model_text(m.model) + "'s position must be a finite point on the battlefield",
                                       {m.model}});
        } else if (at.z != 0.0f) {
            out.push_back(SetUpProblem{"03.02: " + model_text(m.model) +
                                           " must be set up on the battlefield's surface (z 0: there is no terrain)",
                                       {m.model}});
        }
        if (!std::isfinite(m.facing_deg)) {
            out.push_back(SetUpProblem{"D-074: " + model_text(m.model) + "'s facing must be a finite number of degrees",
                                       {m.model}});
        } else if (u.models[index_of[p]].base.shape == BaseShape::Round && m.facing_deg != 0.0f) {
            out.push_back(SetUpProblem{"D-074: " + model_text(m.model) +
                                           " has a round base, which has no facing; its facing must be 0",
                                       {m.model}});
        }
    }
    if (!out.empty()) return out;  // the geometry needs every model once, at a real point
    std::vector<PosedModel> placed(u.models.size());
    std::vector<bool> is_placed(u.models.size(), false);
    for (std::size_t p = 0; p < a.models.size(); ++p) {
        const Model& m = u.models[index_of[p]];
        placed[index_of[p]] = PosedModel{m.id, a.models[p].position, m.base, stored_facing(m.base, a.models[p].facing_deg)};
        is_placed[index_of[p]] = true;
    }
    if (missing > 0) {  // M111 (D-113): an emergency disembark's set-up of the models placed
        std::vector<PosedModel> some;
        for (std::size_t i = 0; i < placed.size(); ++i) {
            if (is_placed[i]) some.push_back(placed[i]);
        }
        placed = std::move(some);
        if (placed.empty()) {
            return {SetUpProblem{"18.05: no model is placed: declare that none can be set up instead (CannotSetUp)", {}}};
        }
    }
    const Where where = disembark != nullptr ? disembark_where(state, *disembark, plan && plan->engage_any)
                                             : where_for(state, u);
    (void)check_placed(view_for(state, side, where), u.id, placed, where, &out);
    return out;
}

std::vector<std::string> set_up_problems(const GameState& state, Side side, const action::DeployUnit& a) {
    std::vector<std::string> out;
    for (SetUpProblem& p : set_up_problem_details(state, side, a)) out.push_back(std::move(p.reason));
    return out;
}

std::vector<std::string> cannot_set_up_problems(const GameState& state, Side side, UnitId unit) {
    if (auto p = unit_problem(state, side, unit, false)) return {*p};
    if (propose_set_up(state, unit)) {
        return {"D-081: " + unit_text(unit) +
                " can be set up (the engine finds a legal spot), so it can't be counted as not set up"};
    }
    return {};
}

std::optional<action::DeployUnit> propose_set_up(const GameState& state, UnitId unit) {
    if (const Unit* r = find_in_reserves(state, unit)) {
        // M110 (D-112): in the Resolve Pre-battle Abilities step 24.31's zone (D-081's scan: no auto-layout slot),
        // otherwise the ingress move's proposal.
        if (state.flow.stage == Stage::PreBattle) return propose(make_planner(state, r->side), *r, Where{});
        return propose_set_up_near(state, unit, reserves_anchor(state, r->side));
    }
    const Unit* u = find_undeployed(state, unit);
    if (u == nullptr) return std::nullopt;
    if (const RecordPlaceUnit* p = placing_step(state, unit)) {
        // M168b (D-175): a rule's set-up: the formation nearest the area's anchor, anywhere it allows.
        const Where w = rule_where(state, *p);
        return scan_near(state, make_view(state, u->side), *u, w, w.anchor);
    }
    return propose(make_planner(state, u->side), *u, where_for(state, *u));
}

std::optional<InfiltratorsArea> infiltrators_area(const GameState& state, UnitId unit) {
    const Unit* u = find_undeployed(state, unit);
    if (u == nullptr || !has_infiltrators(*u)) return std::nullopt;
    InfiltratorsArea a;
    a.side = u->side;
    a.own_zone = zone_of(state, u->side).rect;
    a.enemy_zone = zone_of(state, opponent(u->side)).rect;
    a.map = state.deployment_map.has_value();
    a.keep_away_mm = kInfiltratorsKeepAwayMm;
    for (const Unit& e : state.units) {
        if (e.side == u->side) continue;
        for (const Model& m : e.models) a.enemy_models.push_back(posed_of(m));
    }
    return a;
}

std::vector<SetUpProposal> deployment_proposals(const GameState& state, Side side) {
    std::vector<SetUpProposal> out;
    const Planner p = make_planner(state, side);
    for (const Unit& u : state.undeployed) {
        if (u.side != side) continue;
        out.push_back(SetUpProposal{u.id, propose(p, u, where_for(state, u))});
    }
    return out;
}

// ---- M110 (D-112): strategic reserves ----

const Unit* find_in_reserves(const GameState& state, UnitId id) {
    for (const Unit& u : state.reserves) {
        if (u.id == id) return &u;
    }
    return nullptr;
}

int reserves_points(const GameState& state, Side side) {
    int points = 0;
    for (const Unit& u : state.reserves) {
        if (u.side != side) continue;
        points += u.points;
        // M111 (D-113): 20.01 "including those embarked within TRANSPORTS that are themselves placed in strategic
        // reserves".
        for (const Unit* e : embarked_units(state, u.id)) points += e->points;
    }
    return points;
}

bool ingress_bars_enemy_zone(const GameState& state) { return state.flow.battle_round < kReservesDestroyedRound; }

ArrivalRules arrival_rules(const GameState& state, const Unit& unit) {
    ArrivalRules r;
    const int round = state.flow.battle_round;
    // A permission's round bonus, plain or (D-166: "deep_strike", only for a unit with 24.09 Deep Strike) for its
    // Deep Strike set-up alone, each with the record that gives the largest.
    int plus = 0;
    int deep_strike_plus = 0;
    std::optional<std::uint32_t> plus_record;
    std::optional<std::uint32_t> deep_strike_plus_record;
    std::optional<std::uint32_t> from_first;
    std::optional<std::uint32_t> deep_strike_from_first;
    const bool deep_strike = has_deep_strike(unit);
    const Side turn = state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);  // 07.02
    const bool in_own_movement_phase = turn == unit.side && phase_of(state.flow.stage) == Phase::Movement;
    if (records_in_play(state)) {
        for (const RecordSetUpRule& p : record_set_up_permissions(state, unit)) {
            if (p.permission.deep_strike && !deep_strike) continue;  // D-166: read only for a unit with Deep Strike
            if (p.permission.your_movement_phase && !in_own_movement_phase) continue;  // D-172: "In your Movement phase"
            int& bonus = p.permission.deep_strike ? deep_strike_plus : plus;
            std::optional<std::uint32_t>& bonus_record = p.permission.deep_strike ? deep_strike_plus_record : plus_record;
            if (p.permission.round_plus > bonus) {
                bonus = p.permission.round_plus;
                bonus_record = p.record;
            }
            // "from the first battle round": a unit that started the battle in Reserves (own decision, not a repositioned
            // one, 20.02: Bestial Raiders' "if this unit begins the game in Strategic Reserves"). M181b (D-199, F2): or a
            // repositioned one by a "repositioned" permission ("This unit can make an ingress move in your next Movement
            // phase (including in your first turn)"), and "must" in its player's Movement phase.
            if (p.permission.from_round == 1 && (!unit.repositioned || p.permission.repositioned)) {
                if (p.permission.must && in_own_movement_phase && !r.must) r.must = p.record;
                std::optional<std::uint32_t>& to = p.permission.deep_strike ? deep_strike_from_first : from_first;
                if (!to) to = p.record;
            }
            if (!p.permission.marker.empty()) {
                // M168b (D-175): a marker's area, in the unit's player's own Movement phase (its Reinforcements step).
                if (!in_own_movement_phase) continue;
                for (const RuleMarker& m : state.markers) {
                    if (m.side != unit.side || m.name != p.permission.marker) continue;
                    r.markers.push_back(BasePose{m.position, Base{BaseShape::Round, m.diameter_mm, 0.0f}, 0.0f});
                }
                r.marker_mm = inches_to_mm(static_cast<float>(p.permission.marker_in));
                r.marker_keep_away_mm = inches_to_mm(static_cast<float>(p.permission.marker_more_than_in));
                if (!r.markers.empty() && !r.marker_record) r.marker_record = p.record;
                continue;
            }
            if (p.permission.edge_in > 0) {
                // M204 (D-234, RS1): "wholly within 8\" of the battlefield edge and more than 6\" ... from all enemy
                // units" (IMPOSING ARRIVAL): the widest edge, and its keep-away.
                r.edge_mm = std::max(r.edge_mm, inches_to_mm(static_cast<float>(p.permission.edge_in)));
                if (p.permission.more_than_in > 0) {
                    r.keep_away_mm = std::min(r.keep_away_mm, inches_to_mm(static_cast<float>(p.permission.more_than_in)));
                }
            }
            if (p.permission.deep_strike && p.permission.more_than_in > 0) {
                r.deep_strike_keep_away_mm = std::min(r.deep_strike_keep_away_mm,
                                                      inches_to_mm(static_cast<float>(p.permission.more_than_in)));
            }
        }
    }
    // M160 (D-166, R2): a plain arrival reads the plain bonus; a Deep Strike set-up reads the larger of the two.
    const int effective = round + plus;
    const int deep_strike_effective = round + std::max(plus, deep_strike_plus);
    const bool plain = effective >= kFirstIngressRound || from_first.has_value();
    const bool by_deep_strike =
        deep_strike && (deep_strike_effective >= kFirstIngressRound || deep_strike_from_first.has_value());
    r.open = plain || by_deep_strike;
    r.deep_strike_only = r.open && !plain;
    r.enemy_zone_barred = effective < kReservesDestroyedRound;  // a Deep Strike set-up is not barred anyway (24.09)
    if (round < kFirstIngressRound && r.open) {
        if (plain) {
            r.record = from_first ? from_first : plus_record;
        } else {
            r.record = deep_strike_from_first ? deep_strike_from_first
                                              : (deep_strike_plus_record ? deep_strike_plus_record : plus_record);
        }
    }
    return r;
}

bool ingress_needs_deep_strike(const GameState& state, const action::DeployUnit& a) {
    const Unit* u = find_in_reserves(state, a.unit);
    if (u == nullptr || !has_deep_strike(*u) || a.models.size() != u->models.size()) return false;
    // M160 (D-166, R2): an arrival only a Deep Strike permission opened is a Deep Strike set-up.
    if (records_in_play(state) && arrival_rules(state, *u).deep_strike_only) return true;
    std::vector<PosedModel> placed;
    for (const Model& m : u->models) {
        const auto it = std::find_if(a.models.begin(), a.models.end(), [&m](const ModelPlacement& p) { return p.model == m.id; });
        if (it == a.models.end()) return false;
        placed.push_back(PosedModel{m.id, it->position, m.base, stored_facing(m.base, it->facing_deg)});
    }
    const SetUpView view = make_view(state, u->side);
    Where full = where_for(state, *u);  // M160 (D-166): with the unit's arrival rules and the denials
    full.deep_strike = true;
    Where plain = full;
    plain.deep_strike = false;
    return check_placed(view, u->id, placed, full, nullptr) && !check_placed(view, u->id, placed, plain, nullptr);
}

std::optional<action::DeployUnit> propose_set_up_near(const GameState& state, UnitId unit, const Position& anchor) {
    const Unit* u = find_in_reserves(state, unit);
    if (u == nullptr && placing_step(state, unit) != nullptr) {
        // M169 (D-176): a unit a rule sets up (its SetUpByRule decision, D-175), in the area its rule gives
        // (where_for): the bot's candidate set-ups. Nothing for any other unit not in reserves.
        u = find_undeployed(state, unit);
    }
    if (u == nullptr || u->models.empty()) return std::nullopt;
    return scan_near(state, make_view(state, u->side), *u, where_for(state, *u), anchor);
}

Position reserves_anchor(const GameState& state, Side side) {
    const float w = state.battlefield.width_mm;
    const float d = state.battlefield.depth_mm;
    switch (battlefield_edge_of(state, side)) {  // M118 (D-120): the role's edge on a map
        case BattlefieldEdge::South: return Position{0.5f * w, 0.0f, 0.0f};
        case BattlefieldEdge::North: return Position{0.5f * w, d, 0.0f};
        case BattlefieldEdge::East: return Position{w, 0.5f * d, 0.0f};
        case BattlefieldEdge::West: return Position{0.0f, 0.5f * d, 0.0f};
    }
    return Position{0.5f * w, 0.0f, 0.0f};
}

std::optional<IngressArea> ingress_area(const GameState& state, UnitId unit) {
    const Unit* u = find_in_reserves(state, unit);
    if (u == nullptr) return std::nullopt;
    IngressArea a;
    a.side = u->side;
    a.field = Rect{0.0f, 0.0f, state.battlefield.width_mm, state.battlefield.depth_mm};
    a.edge_mm = kIngressEdgeMm;
    a.keep_away_mm = kIngressKeepAwayMm;
    a.deep_strike = has_deep_strike(*u);
    a.enemy_zone_barred = ingress_bars_enemy_zone(state);
    if (records_in_play(state)) {
        // M160 (D-166, R2): the unit's arrival rules (set_up_problems also checks a record's denials, not drawn here).
        const ArrivalRules r = arrival_rules(state, *u);
        a.enemy_zone_barred = r.enemy_zone_barred;
        if (a.deep_strike) a.keep_away_mm = r.deep_strike_keep_away_mm;
        if (!a.deep_strike) {  // M204 (D-234, RS1): a record's wider edge and its keep-away
            a.edge_mm = r.edge_mm;
            a.keep_away_mm = r.keep_away_mm;
        }
    }
    a.enemy_zone = zone_of(state, opponent(u->side)).rect;
    a.map = state.deployment_map.has_value();
    for (const Unit& e : state.units) {
        if (e.side == u->side) continue;
        for (const Model& m : e.models) a.enemy_models.push_back(posed_of(m));
    }
    return a;
}

// ---- M111 (D-113): transports ----

std::optional<action::DeployUnit> propose_disembark(const GameState& state, UnitId unit, DisembarkMode mode) {
    if (mode == DisembarkMode::Emergency) return std::nullopt;
    const std::optional<DisembarkInProgress> d = disembark_as(state, unit, mode);
    if (!d) return std::nullopt;
    const Unit* t = state.find_unit(d->transport);
    if (t == nullptr || t->models.empty()) return std::nullopt;
    const Unit& u = find_embarked(state, unit)->unit;
    if (u.models.empty()) return std::nullopt;
    return propose_around(state, u, disembark_where(state, *d, false));
}

std::optional<EmergencyPlan> emergency_disembark_plan(const GameState& state) {
    const DisembarkInProgress* d = current_disembark(state);
    if (d == nullptr || d->mode != DisembarkMode::Emergency) return std::nullopt;
    const EmbarkedUnit* e = find_embarked(state, d->unit);
    if (e == nullptr) return std::nullopt;
    const Unit& u = e->unit;
    EmergencyPlan plan;
    plan.proposal = action::DeployUnit{u.id, {}};
    if (u.models.empty()) return plan;
    // 18.05: wholly within 6" (and as close as possible: the nearest spots first, TODO(if-possible)), unengaged.
    if (auto a = propose_around(state, u, disembark_where(state, *d, false))) {
        plan.proposal = std::move(*a);
        return plan;
    }
    // The app's "Or": not possible while remaining unengaged, so engaged.
    plan.engage_any = true;
    const Where engaged = disembark_where(state, *d, true);
    if (auto a = propose_around(state, u, engaged)) {
        plan.proposal = std::move(*a);
        return plan;
    }
    // "Each model that still cannot be set up is destroyed": as many as the engine can place.
    std::optional<action::DeployUnit> some = place_one_by_one(state, view_for(state, u.side, engaged), u, engaged, true);
    plan.proposal = some ? std::move(*some) : action::DeployUnit{u.id, {}};
    plan.max_omitted = u.models.size() - plan.proposal.models.size();
    return plan;
}

std::optional<DisembarkArea> disembark_area(const GameState& state, UnitId unit, std::optional<DisembarkMode> mode) {
    std::optional<DisembarkInProgress> d;
    bool engage_any = false;
    if (mode) {
        d = disembark_as(state, unit, *mode);
    } else if (const DisembarkInProgress* c = current_disembark(state); c != nullptr && c->unit == unit) {
        d = *c;
        if (c->mode == DisembarkMode::Emergency) {
            const std::optional<EmergencyPlan> plan = emergency_disembark_plan(state);
            engage_any = plan && plan->engage_any;
        }
    }
    if (!d) return std::nullopt;
    const EmbarkedUnit* e = find_embarked(state, unit);
    if (e == nullptr) return std::nullopt;
    if (d->mode != DisembarkMode::Emergency) {
        const Unit* t = state.find_unit(d->transport);
        if (t == nullptr || t->models.empty()) return std::nullopt;
    }
    const Where w = disembark_where(state, *d, engage_any);
    DisembarkArea a;
    a.side = e->unit.side;
    a.unit = unit;
    a.transport_unit = d->transport;
    a.mode = d->mode;
    a.transport = PosedModel{w.transport_model, w.transport.position, w.transport.base, w.transport.facing_deg};
    a.distance_mm = w.distance_mm;
    a.may_engage = w.may_engage;
    a.engage_any = w.engage_any;
    a.ingress_rules = w.ingress_rules;
    a.deep_strike = w.deep_strike;
    a.enemy_zone_barred = w.enemy_zone_barred;
    for (const Unit& other : state.units) {
        if (other.side == a.side) continue;
        for (const Model& m : other.models) a.enemy_models.push_back(posed_of(m));
    }
    return a;
}

// ---- M149 (D-151): app 01.02.03, a model returned (or revived) to a unit on the battlefield ----

namespace {

std::optional<std::string> model_set_up_problem(const GameState& state, UnitId unit, const Model& model,
                                                const std::vector<ModelId>& partners, bool destroyed_ok) {
    const Unit* u = state.find_unit(unit);
    if (u == nullptr || (!destroyed_ok && is_destroyed(*u))) {
        return "01.02.03: " + unit_text(unit) + " is not on the battlefield";
    }
    Where where;
    where.returned = true;
    // "They can be set up engaged with one or more enemy units, but only if those enemy units were already engaged
    // with the unit that model is being returned to."
    where.may_engage = engaged_enemy_units(state, *u);
    const std::vector<PosedModel> placed{posed_of(model)};
    std::vector<SetUpProblem> problems;
    if (!check_placed(view_for(state, u->side, where), unit, placed, where, &problems)) return problems.front().reason;
    // "They must be set up in coherency with models in that unit that started that phase on the battlefield" (03.03).
    std::vector<PosedModel> group;
    for (const Model& m : u->models) {
        if (std::find(partners.begin(), partners.end(), m.id) != partners.end()) group.push_back(posed_of(m));
    }
    if (group.empty()) return std::nullopt;
    group.push_back(placed.front());
    const CoherencyResult c = check_coherency(std::span<const PosedModel>(group));
    const auto in = [&model](const std::vector<ModelId>& ids) {
        return std::find(ids.begin(), ids.end(), model.id) != ids.end();
    };
    if (in(c.isolated)) {
        return "01.02.03: " + model_text(model.id) + " would be more than 2\" from every model of " + unit_text(unit) +
               " that started the phase on the battlefield (03.03)";
    }
    if (in(c.too_far)) {
        return "01.02.03: " + model_text(model.id) + " would be more than 9\" from a model of " + unit_text(unit) +
               " that started the phase on the battlefield (03.03)";
    }
    return std::nullopt;
}

}  // namespace

std::optional<std::string> returned_model_problem(const GameState& state, UnitId unit, const Model& model,
                                                  const std::vector<ModelId>& partners) {
    return model_set_up_problem(state, unit, model, partners, false);
}

std::optional<std::string> set_back_up_problem(const GameState& state, UnitId unit, const Model& model) {
    std::vector<ModelId> partners;
    if (const Unit* u = state.find_unit(unit)) {
        for (const Model& m : u->models) partners.push_back(m.id);
    }
    return model_set_up_problem(state, unit, model, partners, true);
}

std::vector<Position> returned_model_positions(const GameState& state, UnitId unit, const Model& model,
                                               const std::vector<ModelId>& partners, std::size_t cap) {
    std::vector<Position> out;
    const Unit* u = state.find_unit(unit);
    if (u == nullptr || cap == 0) return out;
    // Own decision (D-151): base to base plus 1" around each partner, every 30 degrees, partners in model order.
    const float gap = inches_to_mm(1.0f);
    for (const Model& p : u->models) {
        if (std::find(partners.begin(), partners.end(), p.id) == partners.end()) continue;
        const float reach = circumscribed_radius(p.base) + circumscribed_radius(model.base) + gap;
        for (int step = 0; step < 12; ++step) {
            Model c = model;
            c.position = point_around(p.position, reach, 30.0 * step);
            c.facing_deg = 0.0f;
            if (returned_model_problem(state, unit, c, partners)) continue;
            out.push_back(c.position);
            if (out.size() >= cap) return out;
        }
    }
    return out;
}

}  // namespace wh40k::core
