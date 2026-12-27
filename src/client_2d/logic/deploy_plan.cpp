#include "deploy_plan.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <variant>

#include "base_shape.hpp"
#include "battlefield_view.hpp"
#include "core/data/formation.hpp"
#include "core/data/load_error.hpp"
#include "core/data/zone_layout.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/primitives.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

float facing_for(const core::Base& base, float facing_deg) {
    return base.shape == core::BaseShape::Round ? 0.0f : core::footprint_facing_deg(facing_deg);  // D-074
}

// M118 (D-120): r minus z, as up to four boxes (the drawing of an ingress strip beside a map's enemy zone).
std::vector<core::Rect> rect_minus(const core::Rect& r, const core::Rect& z) {
    if (!(r.min_x < z.max_x && z.min_x < r.max_x && r.min_y < z.max_y && z.min_y < r.max_y)) return {r};
    std::vector<core::Rect> out;
    if (z.min_y > r.min_y) out.push_back(core::Rect{r.min_x, r.min_y, r.max_x, z.min_y});
    if (z.max_y < r.max_y) out.push_back(core::Rect{r.min_x, z.max_y, r.max_x, r.max_y});
    const float lo = std::max(r.min_y, z.min_y);
    const float hi = std::min(r.max_y, z.max_y);
    if (z.min_x > r.min_x) out.push_back(core::Rect{r.min_x, lo, z.min_x, hi});
    if (z.max_x < r.max_x) out.push_back(core::Rect{z.max_x, lo, r.max_x, hi});
    return out;
}

}  // namespace

std::optional<DeployPlan> DeployPlan::start(const core::GameState& state, core::UnitId unit) {
    const core::Unit* u = core::find_undeployed(state, unit);
    if (u == nullptr) u = core::find_in_reserves(state, unit);  // M110 (D-112): an ingress move or 24.31's set-up
    const core::EmbarkedUnit* embarked = core::find_embarked(state, unit);  // M111 (D-113): a disembark's set-up
    if (u == nullptr && embarked != nullptr) u = &embarked->unit;
    if (u == nullptr) return std::nullopt;
    const std::optional<core::action::DeployUnit> proposal =
        embarked != nullptr ? core::propose_current_disembark(state) : core::propose_set_up(state, unit);
    if (proposal) {
        std::optional<DeployPlan> plan = from_action(state, *proposal);
        if (plan) {
            plan->from_proposal_ = true;
            return plan;
        }
    }
    if (embarked != nullptr) {
        // M111 (D-113): no full proposal: the models in a row beside the TRANSPORT model (as it was, for an emergency
        // disembark), for the player to place by hand.
        const std::optional<core::DisembarkArea> area = core::disembark_area(state, unit);
        if (!area) return std::nullopt;
        DeployPlan plan;
        plan.unit_ = unit;
        plan.side_ = u->side;
        const core::BasePose t = area->transport.pose();
        float x = t.position.x + core::base_extents(t.base, t.facing_deg).half_x_mm;
        for (const core::Model& m : u->models) {
            const float r = core::base_extents(m.base, 0.0f).half_x_mm;
            x += r + 1.0f;
            plan.models_.push_back(Placed{m.id, m.base, core::Position{x, t.position.y, 0.0f}, 0.0f});
            x += r;
        }
        return plan;
    }
    // No legal spot found (D-081): the unit's formation at the middle of its zone's front line, measured as the
    // auto-layout measures it (core/data: geometry, not a rule), for the player to move by hand.
    DeployPlan plan;
    plan.unit_ = unit;
    plan.side_ = u->side;
    std::vector<core::Model> models = u->models;
    if (state.deployment_map) {
        // M118 (D-120): a deployment map's zone has no front line: every model at the zone's inner point (the middle of
        // its largest piece), for the player to spread out.
        const core::Position at = zone_inner_point(state, u->side);
        for (const core::Model& m : models) {
            plan.models_.push_back(Placed{m.id, m.base, at, facing_for(m.base, m.facing_deg)});
        }
        return plan;
    }
    std::vector<core::Base> bases;
    for (const core::Model& m : models) bases.push_back(m.base);
    const core::DeploymentZone& zone = state.side(u->side).deployment_zone.value();
    core::Formation f;
    f.ranks = core::fewest_coherent_ranks(bases, state.battlefield, zone).value_or(1);
    f.centre_x_mm = state.battlefield.width_mm * 0.5f;
    try {
        core::place_formation(models, f, state.battlefield, zone, "M76 placement");
    } catch (const core::DataError&) {
        // No formation can be placed there (an east or west zone, which hand deployment refuses, D-081): every model
        // at the zone's centre, for the player to spread out.
        const core::Rect r = core::zone_rect(state.battlefield, zone);
        for (core::Model& m : models) {
            m.position = core::Position{(r.min_x + r.max_x) * 0.5f, (r.min_y + r.max_y) * 0.5f, 0.0f};
            m.facing_deg = 0.0f;
        }
    }
    for (const core::Model& m : models) {
        plan.models_.push_back(Placed{m.id, m.base, core::Position{m.position.x, m.position.y, 0.0f},
                                      facing_for(m.base, m.facing_deg)});
    }
    return plan;
}

std::optional<DeployPlan> DeployPlan::from_action(const core::GameState& state, const core::action::DeployUnit& action) {
    const core::Unit* u = core::find_undeployed(state, action.unit);
    if (u == nullptr) u = core::find_in_reserves(state, action.unit);  // M110 (D-112)
    if (u == nullptr) {
        if (const core::EmbarkedUnit* e = core::find_embarked(state, action.unit)) u = &e->unit;  // M111 (D-113)
    }
    if (u == nullptr || action.models.size() != u->models.size()) return std::nullopt;
    DeployPlan plan;
    plan.unit_ = u->id;
    plan.side_ = u->side;
    for (const core::Model& m : u->models) {
        const auto at = std::find_if(action.models.begin(), action.models.end(),
                                     [&](const core::ModelPlacement& p) { return p.model == m.id; });
        if (at == action.models.end()) return std::nullopt;
        plan.models_.push_back(Placed{m.id, m.base, at->position, facing_for(m.base, at->facing_deg)});
    }
    return plan;
}

const DeployPlan::Placed* DeployPlan::find(core::ModelId model) const {
    for (const Placed& p : models_) {
        if (p.model == model) return &p;
    }
    return nullptr;
}

core::Position DeployPlan::centre() const {
    if (models_.empty()) return core::Position{};
    double x = 0.0;
    double y = 0.0;
    for (const Placed& p : models_) {
        x += p.position.x;
        y += p.position.y;
    }
    const double n = static_cast<double>(models_.size());
    return core::Position{static_cast<float>(x / n), static_cast<float>(y / n), 0.0f};
}

void DeployPlan::translate(float dx_mm, float dy_mm) {
    for (Placed& p : models_) {
        p.position.x += dx_mm;
        p.position.y += dy_mm;
    }
}

bool DeployPlan::move_model(core::ModelId model, core::Position to) {
    for (Placed& p : models_) {
        if (p.model != model) continue;
        p.position = core::Position{to.x, to.y, 0.0f};
        return true;
    }
    return false;
}

bool DeployPlan::turn_model(core::ModelId model, float deg) {
    for (Placed& p : models_) {
        if (p.model != model) continue;
        if (p.base.shape == core::BaseShape::Round) return false;  // D-074: a round base has no facing
        p.facing_deg = core::footprint_facing_deg(p.facing_deg + deg);
        return true;
    }
    return false;
}

void DeployPlan::rotate_block(float deg) {
    if (deg == 0.0f) return;
    const core::Position c = centre();
    double s = 0.0;
    double co = 1.0;
    core::oval_detail::sin_cos_deg(static_cast<double>(deg), s, co);  // core's platform-independent sine and cosine
    for (Placed& p : models_) {
        // Counter-clockwise seen from above with +y north, as a positive facing turns (D-074).
        const double dx = static_cast<double>(p.position.x) - static_cast<double>(c.x);
        const double dy = static_cast<double>(p.position.y) - static_cast<double>(c.y);
        p.position.x = static_cast<float>(static_cast<double>(c.x) + dx * co - dy * s);
        p.position.y = static_cast<float>(static_cast<double>(c.y) + dx * s + dy * co);
        if (p.base.shape != core::BaseShape::Round) p.facing_deg = core::footprint_facing_deg(p.facing_deg + deg);
    }
}

void DeployPlan::arrange_in_ranks(int ranks, float gap_mm, bool front_is_north) {
    arrange(ranks, gap_mm, false, front_is_north);
}

void DeployPlan::arrange_in_ranks(int ranks, float gap_mm, core::BattlefieldEdge home) {
    const bool along_x = home == core::BattlefieldEdge::East || home == core::BattlefieldEdge::West;
    arrange(ranks, gap_mm, along_x, home == core::BattlefieldEdge::South || home == core::BattlefieldEdge::West);
}

core::BattlefieldEdge DeployPlan::ranks_home(const core::GameState& state) const {
    if (state.flow.battle_round == 0) return core::battlefield_edge_of(state, side_);
    const core::Position c = centre();
    const std::pair<core::BattlefieldEdge, float> edges[] = {
        {core::BattlefieldEdge::South, c.y},
        {core::BattlefieldEdge::North, state.battlefield.depth_mm - c.y},
        {core::BattlefieldEdge::West, c.x},
        {core::BattlefieldEdge::East, state.battlefield.width_mm - c.x},
    };
    return std::min_element(std::begin(edges), std::end(edges),
                            [](const auto& a, const auto& b) { return a.second < b.second; })
        ->first;
}

void DeployPlan::arrange(int ranks, float gap_mm, bool along_x, bool front_positive) {
    if (models_.empty()) return;
    const int n = static_cast<int>(models_.size());
    // Exactly `rows` nonempty ranks, the front ones one model longer where the count doesn't divide evenly.
    const int rows = std::clamp(ranks, 1, n);
    const int base_row = n / rows;
    const int longer_rows = n % rows;
    // Every model gets the widest and deepest footprint's room, so ranks line up whatever the bases.
    float width = 0.0f;
    float depth = 0.0f;
    for (const Placed& p : models_) {
        const bool oval = p.base.shape != core::BaseShape::Round;
        // D-074: at facing 0 an oval's length lies along y (towards the enemy); turned 90 degrees for a front along x.
        width = std::max(width, p.base.diameter_mm);
        depth = std::max(depth, oval ? p.base.length_mm : p.base.diameter_mm);
    }
    const core::Position c = centre();
    const float step_across = width + gap_mm;
    const float step_back = (depth + gap_mm) * (front_positive ? -1.0f : 1.0f);  // ranks go back from the front
    const float front = front_positive ? 1.0f : -1.0f;
    int row = 0;
    int col = 0;
    for (int i = 0; i < n; ++i) {
        const int in_row = base_row + (row < longer_rows ? 1 : 0);
        Placed& p = models_[static_cast<std::size_t>(i)];
        const float across = (static_cast<float>(col) - static_cast<float>(in_row - 1) * 0.5f) * step_across;
        const float back =
            front * static_cast<float>(rows - 1) * 0.5f * std::abs(step_back) + static_cast<float>(row) * step_back;
        p.position.x = along_x ? c.x + back : c.x + across;
        p.position.y = along_x ? c.y + across : c.y + back;
        p.position.z = 0.0f;
        p.facing_deg = along_x && p.base.shape != core::BaseShape::Round ? core::footprint_facing_deg(90.0f) : 0.0f;
        if (++col == in_row) {
            col = 0;
            ++row;
        }
    }
    // Uneven ranks put more models at the front: move the formation so its centre is where the unit's was, so pressing
    // the same button again leaves it where it is.
    const core::Position now = centre();
    translate(c.x - now.x, c.y - now.y);
}

std::optional<core::ModelId> DeployPlan::model_at(const core::Position& p) const {
    for (auto it = models_.rbegin(); it != models_.rend(); ++it) {
        if (base_contains(it->pose(), p)) return it->model;
    }
    return std::nullopt;
}

core::action::DeployUnit DeployPlan::action() const {
    core::action::DeployUnit a{unit_, {}};
    a.models.reserve(models_.size());
    for (const Placed& p : models_) a.models.push_back(core::ModelPlacement{p.model, p.position, p.facing_deg});
    return a;
}

std::vector<core::SetUpProblem> DeployPlan::problems(const core::GameState& state) const {
    return core::set_up_problem_details(state, side_, action());
}

std::vector<core::ModelId> models_at_fault(const std::vector<core::SetUpProblem>& problems) {
    std::vector<core::ModelId> out;
    for (const core::SetUpProblem& p : problems) {
        for (const core::ModelId id : p.models) {
            if (std::find(out.begin(), out.end(), id) == out.end()) out.push_back(id);
        }
    }
    return out;
}

DeployChoices deploy_choices(const std::vector<core::GameAction>& legal, core::UnitId unit) {
    DeployChoices out;
    for (const core::GameAction& a : legal) {
        if (const auto* d = std::get_if<core::action::DeployUnit>(&a); d != nullptr && d->unit == unit && !d->models.empty()) {
            if (!out.auto_place) out.auto_place = *d;
        } else if (const auto* c = std::get_if<core::action::CannotSetUp>(&a); c != nullptr && c->unit == unit) {
            if (!out.cannot_set_up) out.cannot_set_up = *c;
        }
    }
    return out;
}

std::optional<core::UnitId> first_undeployed(const core::GameState& state, core::Side side) {
    std::optional<core::UnitId> out;
    for (const core::Unit& u : state.undeployed) {
        if (u.side == side && (!out || u.id < *out)) out = u.id;
    }
    return out;
}

std::string cannot_set_up_text(const core::GameState& state, core::UnitId unit) {
    const core::Unit* u = core::find_undeployed(state, unit);
    if (u == nullptr) u = core::find_in_reserves(state, unit);
    const std::string name = unit_display_name(state, unit);
    const core::Side other = u != nullptr ? core::opponent(u->side) : core::Side::A;
    const std::string scorer = other == core::Side::A ? "Side A" : "Side B";
    std::string out = "No legal spot is left for " + name + ": it counts as destroyed";
    if (u != nullptr && u->points > 0) {
        out += " and " + scorer + " scores its " + std::to_string(u->points) + " points (D-081, D-076).";
    } else {
        out += " (D-081).";
    }
    return out;
}

std::string models_and_points_text(const core::Unit& unit) {
    const std::size_t n = unit.models.size();
    std::string out = std::to_string(n) + (n == 1 ? " model" : " models");
    if (unit.points > 0) out += ", " + std::to_string(unit.points) + " pts";
    return out;
}

std::optional<InfiltratorsView> infiltrators_view(const core::GameState& state, core::UnitId unit) {
    const std::optional<core::InfiltratorsArea> area = core::infiltrators_area(state, unit);
    if (!area) return std::nullopt;
    InfiltratorsView v;
    const core::Rect& z = area->enemy_zone;
    const float width = state.battlefield.width_mm;
    const float depth = state.battlefield.depth_mm;
    // M118 (D-120): on a deployment map no open area is drawn (the zones are of any shape); the rings still are.
    const bool full_width = !area->map && z.min_x <= core::EPS_MM && z.max_x >= width - core::EPS_MM;
    if (full_width && z.max_y >= depth - core::EPS_MM) {
        // A north zone: the open part is south of its front line, 8" back.
        const float edge = z.min_y - area->keep_away_mm;
        if (edge > 0.0f) v.open = core::Rect{0.0f, 0.0f, width, edge};
    } else if (full_width && z.min_y <= core::EPS_MM) {
        const float edge = z.max_y + area->keep_away_mm;  // a south zone: north of it
        if (edge < depth) v.open = core::Rect{0.0f, edge, width, depth};
    }
    for (const core::PosedModel& m : area->enemy_models) {
        v.rings.push_back(Ring{m.id, RingKind::KeepAway, area->keep_away_mm, std::nullopt});
    }
    return v;
}

std::optional<IngressView> ingress_view(const core::GameState& state, core::UnitId unit) {
    if (state.flow.stage == core::Stage::PreBattle) return std::nullopt;
    const std::optional<core::IngressArea> area = core::ingress_area(state, unit);
    if (!area) return std::nullopt;
    IngressView v;
    v.deep_strike = area->deep_strike;
    const core::Rect& f = area->field;
    if (area->deep_strike) {
        v.open.push_back(f);
    } else {
        const float e = area->edge_mm;
        std::vector<core::Rect> strips{core::Rect{f.min_x, f.min_y, f.max_x, f.min_y + e},
                                       core::Rect{f.min_x, f.max_y - e, f.max_x, f.max_y},
                                       core::Rect{f.min_x, f.min_y, f.min_x + e, f.max_y},
                                       core::Rect{f.max_x - e, f.min_y, f.max_x, f.max_y}};
        const core::Rect& z = area->enemy_zone;
        for (core::Rect r : strips) {
            if (area->enemy_zone_barred && area->map) {
                // M118 (D-120): a map's enemy zone by its bounds (the drawing only: core's check is the rule).
                for (const core::Rect& piece : rect_minus(r, z)) {
                    if (piece.max_x - piece.min_x > core::EPS_MM && piece.max_y - piece.min_y > core::EPS_MM) {
                        v.open.push_back(piece);
                    }
                }
                continue;
            }
            if (area->enemy_zone_barred) {
                // A zone across the battlefield's width (north or south) cuts each strip at its front line; any other
                // zone takes out the strips it overlaps (the drawing only: core's check is the rule).
                const bool full_width = z.min_x <= f.min_x + core::EPS_MM && z.max_x >= f.max_x - core::EPS_MM;
                if (full_width && z.max_y >= f.max_y - core::EPS_MM) r.max_y = std::min(r.max_y, z.min_y);
                else if (full_width && z.min_y <= f.min_y + core::EPS_MM) r.min_y = std::max(r.min_y, z.max_y);
                else if (r.min_x < z.max_x && z.min_x < r.max_x && r.min_y < z.max_y && z.min_y < r.max_y) continue;
            }
            if (r.max_x - r.min_x > core::EPS_MM && r.max_y - r.min_y > core::EPS_MM) v.open.push_back(r);
        }
    }
    for (const core::PosedModel& m : area->enemy_models) {
        v.rings.push_back(Ring{m.id, RingKind::KeepAway, area->keep_away_mm, std::nullopt});
    }
    return v;
}

std::vector<core::Rect> arrival_area(const core::GameState& state, core::UnitId unit) {
    std::vector<core::Rect> out;
    if (state.flow.stage == core::Stage::PreBattle) return out;
    const std::optional<core::IngressArea> area = core::ingress_area(state, unit);
    if (!area) return out;
    const core::Rect& f = area->field;
    const core::RegionRef zone = core::zone_of(state, core::opponent(area->side));
    const auto in_enemy_zone = [&](const core::Position& p) {
        if (zone.geometry == nullptr) {
            const core::Rect& z = area->enemy_zone;
            return p.x > z.min_x && p.x < z.max_x && p.y > z.min_y && p.y < z.max_y;
        }
        return std::any_of(zone.geometry->inside.begin(), zone.geometry->inside.end(), [&](const core::TerrainShape& s) {
            const std::vector<core::Position>& v = s.vertices;  // convex, counter-clockwise
            for (std::size_t i = 0; i < v.size(); ++i) {
                const core::Position& a = v[i];
                const core::Position& b = v[(i + 1) % v.size()];
                if ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) < 0.0f) return false;
            }
            return !v.empty();
        });
    };
    const float cell = core::inches_to_mm(0.25f);
    const int columns = static_cast<int>(std::lround((f.max_x - f.min_x) / cell));
    const int rows = static_cast<int>(std::lround((f.max_y - f.min_y) / cell));
    std::vector<const core::PosedModel*> close;
    for (int row = 0; row < rows; ++row) {
        const float y0 = f.min_y + static_cast<float>(row) * cell;
        const float y = y0 + 0.5f * cell;
        close.clear();
        for (const core::PosedModel& m : area->enemy_models) {
            const float reach = area->keep_away_mm + 0.5f * std::max(m.base.diameter_mm, m.base.length_mm);
            if (std::abs(m.position.y - y) <= reach) close.push_back(&m);
        }
        int from = -1;  // the first column of the strip being built
        for (int column = 0; column <= columns; ++column) {
            bool free = column < columns;
            if (free) {
                const core::Position p{f.min_x + (static_cast<float>(column) + 0.5f) * cell, y, 0.0f};
                if (!area->deep_strike) {
                    const float edge = std::min({p.x - f.min_x, f.max_x - p.x, p.y - f.min_y, f.max_y - p.y});
                    free = edge < area->edge_mm && !(area->enemy_zone_barred && in_enemy_zone(p));
                }
                const core::BasePose point{p, core::Base{core::BaseShape::Round, 0.0f, 0.0f}, 0.0f};
                free = free && std::none_of(close.begin(), close.end(), [&](const core::PosedModel* m) {
                    return core::base_distance(m->pose(), point) <= area->keep_away_mm;
                });
            }
            if (free && from < 0) from = column;
            if (!free && from >= 0) {
                out.push_back(core::Rect{f.min_x + static_cast<float>(from) * cell, y0,
                                         f.min_x + static_cast<float>(column) * cell, y0 + cell});
                from = -1;
            }
        }
    }
    return out;
}

std::vector<ReserveLine> reserves_lines(const core::GameState& state, core::Side side) {
    std::vector<ReserveLine> out;
    for (const core::Unit& u : state.reserves) {
        if (u.side != side) continue;
        out.push_back({u.id, unit_display_name(state, u.id) + ": " + models_and_points_text(u) +
                                 (core::has_deep_strike(u) ? ", Deep Strike" : "")});
    }
    return out;
}

std::string reserves_heading(const core::GameState& state, core::Side side) {
    if (state.flow.battle_round >= core::kFirstIngressRound) return "IN RESERVES";  // read every frame: no records then
    const bool sooner = std::any_of(state.reserves.begin(), state.reserves.end(), [&](const core::Unit& u) {
        if (u.side != side) return false;
        const std::vector<core::RecordSetUpRule> rules = core::record_set_up_permissions(state, u);
        return std::any_of(rules.begin(), rules.end(), [&](const core::RecordSetUpRule& r) {
            return (r.permission.from_round == 1 || r.permission.round_plus > 0) &&
                   (!r.permission.deep_strike || core::has_deep_strike(u));
        });
    });
    if (sooner) return "IN RESERVES";
    return "IN RESERVES UNTIL ROUND " + std::to_string(core::kFirstIngressRound);
}

std::string reserves_note(const core::GameState& state) {
    const int round = state.flow.battle_round;
    std::string when;
    if (round < core::kFirstIngressRound) {
        when = "They arrive by an ingress move from battle round 2";
    } else if (round <= core::kReservesDestroyedRound) {
        when = "They arrive by an ingress move in their player's Move Units step";
    } else {
        when = "They arrive by an ingress move";
    }
    return when + " (20.03, 20.04): wholly within 6\" of a battlefield edge and more than 8\" from every enemy unit, not "
                  "in the opponent's deployment zone before battle round 3 (Deep Strike: anywhere more than 8\" away). "
                  "Units not arrived by the end of battle round 3 are destroyed.";
}

std::optional<DisembarkView> disembark_view(const core::GameState& state, core::UnitId unit) {
    const std::optional<core::DisembarkArea> area = core::disembark_area(state, unit);
    if (!area) return std::nullopt;
    DisembarkView v;
    v.centre = area->transport.position;
    const core::BaseExtents e = core::base_extents(area->transport.base, area->transport.facing_deg);
    v.radius_mm = std::max(e.half_x_mm, e.half_y_mm) + area->distance_mm;
    v.mode = area->mode;
    v.engage = area->engage_any || !area->may_engage.empty();
    if (area->ingress_rules) {
        for (const core::PosedModel& m : area->enemy_models) {
            v.rings.push_back(Ring{m.id, RingKind::KeepAway, core::kIngressKeepAwayMm, std::nullopt});
        }
    }
    return v;
}

std::vector<ReserveLine> embarked_lines(const core::GameState& state, core::Side side) {
    std::vector<ReserveLine> out;
    for (const core::EmbarkedUnit& e : state.embarked) {
        if (e.unit.side != side) continue;
        const core::Unit* t = core::find_unit_anywhere(state, e.transport);
        // D-185: the board's names, without the ids the board never shows.
        std::string where =
            t != nullptr ? unit_display_name(state, t->id) : "unit " + std::to_string(e.transport.v);
        if (t != nullptr && core::find_in_reserves(state, t->id) != nullptr) where += ", in strategic reserves";
        out.push_back({e.unit.id, unit_display_name(state, e.unit.id) + ": " + models_and_points_text(e.unit) +
                                      ", embarked within " + where});
    }
    return out;
}

}  // namespace wh40k::client
