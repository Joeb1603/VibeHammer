#include "normal/target_marker.hpp"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <string>
#include <utility>
#include <variant>

#include "analysis/threat.hpp"
#include "bot.hpp"
#include "core/engine/engine.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/flow.hpp"
#include "core/state/queries.hpp"
#include "directions.hpp"
#include "normal/objectives.hpp"
#include "normal/shooting.hpp"
#include "normal/value.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;
using core::Position;

constexpr std::size_t kSpotsKept = 8;
constexpr float kPairIn = 14.0f;       // two enemy units this close can both stand within 6" of a spot between them
constexpr float kOverObjectiveIn = 3.0f;  // a spot this close to an objective's centre covers who comes to it

PolicyResult single(GameAction a, std::string reason) { return PolicyResult{std::move(a), std::move(reason), {}}; }

std::string share_text(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", v);
    return buf;
}

// The battlefield turns this side has left after this one: 07.02, one a battle round.
int later_turns(const GameState& state) { return std::max(0, state.battle_rounds - state.flow.battle_round); }

const core::RecordEffect* effect_at(const GameState& state, std::uint32_t record, std::uint32_t effect) {
    if (!state.army_rules || record >= state.army_rules->records.size()) return nullptr;
    const core::RuleRecord& r = state.army_rules->records[record];
    return effect < r.effects.size() ? &r.effects[effect] : nullptr;
}

const core::RecordPlaceMarker* replacing_step(const core::RecordEffect& e) {
    for (const core::RecordStep& st : e.steps) {
        const auto* p = std::get_if<core::RecordPlaceMarker>(&st);
        if (p != nullptr && p->replaces) return p;
    }
    return nullptr;
}

// The unit whose target marker's rule `a` uses, in a window.
std::optional<core::UnitId> marker_use(const GameState& state, const GameAction& a) {
    const auto* r = std::get_if<core::action::UseRule>(&a);
    if (r == nullptr || !r->unit) return std::nullopt;
    const core::RecordEffect* e = effect_at(state, r->record, r->effect);
    return e != nullptr && replacing_step(*e) != nullptr ? r->unit : std::nullopt;
}

// The unit whose target marker is being placed or moved (a place_marker step with "replaces"), if one is.
std::optional<core::UnitId> placing_unit(const GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::PlaceMarker>(state.pending->kind) ||
        !state.flow.rule_running) {
        return std::nullopt;
    }
    const core::RuleResolution& res = *state.flow.rule_running;
    const core::RecordEffect* e = effect_at(state, res.rule.record, res.rule.effect);
    if (e == nullptr || res.step >= e->steps.size()) return std::nullopt;
    const auto* p = std::get_if<core::RecordPlaceMarker>(&e->steps[res.step]);
    return p != nullptr && p->replaces ? std::optional(std::get<core::decision::PlaceMarker>(state.pending->kind).unit)
                                       : std::nullopt;
}

Position centroid(const core::Unit& u) {
    Position c{};
    const auto n = static_cast<float>(u.models.size());
    for (const core::Model& m : u.models) {
        c.x += m.position.x / n;
        c.y += m.position.y / n;
    }
    return c;
}

}  // namespace

std::optional<Warhead> unspent_warhead(const core::Unit& unit) {
    for (const core::Model& m : unit.models) {
        for (std::size_t w = 0; w < m.weapons.size(); ++w) {
            for (std::size_t p = 0; p < m.weapons[w].profiles.size(); ++p) {
                const core::WeaponProfile& profile = m.weapons[w].profiles[p];
                if (!profile.has<core::ability::PlasmaWarhead>() || !analysis::profile_supported(m.weapons[w], profile)) continue;
                return Warhead{m.id, w, p};
            }
        }
    }
    return std::nullopt;
}

// ---- WarheadValues ----

WarheadValues::WarheadValues(analysis::OddsCache& cache, const GameState& state, core::UnitId unit)
    : cache_(&cache), state_(&state), unit_(unit) {
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr || u->models.empty()) return;
    weapon_ = unspent_warhead(*u);
    if (const core::RuleMarker* m = core::target_marker(state, *u)) marker_ = m->position;
}

double WarheadValues::share(const core::Unit& target) const {
    if (!weapon_ || target.models.empty()) return 0.0;
    for (const auto& [id, v] : shares_) {
        if (id == target.id) return v;
    }
    double v = 0.0;
    if (const core::Unit* u = state_->find_unit(unit_)) {
        const core::ShotDeclaration shot{weapon_->model, weapon_->weapon, weapon_->profile, target.id};
        const std::vector<core::WeaponSelection> sel = core::make_weapon_selections(
            *state_, *u, core::ShootingType::Normal, std::span<const core::ShotDeclaration>(&shot, 1));
        const std::vector<core::AttackBatch> batches =
            core::gather_attack_batches(*state_, sel, core::shooting_context(*state_, *u, core::ShootingType::Normal));
        for (const analysis::TargetOutcome& o : evaluate_in_best_order(*cache_, *state_, batches)) {
            v += unit_share(*state_, target, o.outcome.model_equivalents);
        }
    }
    shares_.emplace_back(target.id, v);
    return v;
}

double WarheadValues::fire(const Position& at, std::optional<core::UnitId> without) const {
    const core::Unit* us = state_->find_unit(unit_);
    if (!weapon_ || us == nullptr) return 0.0;
    double v = 0.0;
    for (const core::Unit& t : state_->units) {
        if (t.models.empty() || t.id == without || !core::within_plasma_warhead(at, t)) continue;
        v += t.side == us->side ? -share(t) : share(t);
    }
    return v;
}

double WarheadValues::now(std::optional<core::UnitId> without) const { return marker_ ? fire(*marker_, without) : 0.0; }

double WarheadValues::next(const Position& at) const {
    const core::Unit* us = state_->find_unit(unit_);
    if (!weapon_ || us == nullptr || later_turns(*state_) == 0) return 0.0;
    std::vector<const core::ObjectiveArea*> covered;
    if (state_->mission) {
        for (const core::ObjectiveArea& o : state_->mission->objectives) {
            if (core::centre_distance(at, o.centre) <= core::inches_to_mm(kOverObjectiveIn)) covered.push_back(&o);
        }
    }
    double v = 0.0;
    double comes = 0.0;  // the most valuable enemy unit that can come to the objective the spot covers
    for (const core::Unit& t : state_->units) {
        if (t.models.empty()) continue;
        const bool within = core::within_plasma_warhead(at, t);
        if (t.side == us->side) {
            if (within) v -= kFriendsThere * share(t);
            continue;
        }
        if (!within && covered.empty()) continue;
        const float move = analysis::threat_ranges(t, cache_->records()).move_mm;
        const bool holds = state_->mission && std::any_of(state_->mission->objectives.begin(), state_->mission->objectives.end(),
                                                          [&](const core::ObjectiveArea& o) { return oc_within(t, o) > 0; });
        if (within) {
            const double stays = !(move > 0.0f)                          ? 1.0
                                 : holds || core::is_engaged(*state_, t) ? kStaysThere
                                                                         : kMovesOff;
            v += stays * share(t);
        } else if (!holds) {
            const bool reaches = std::any_of(covered.begin(), covered.end(), [&](const core::ObjectiveArea* o) {
                return core::within(area_gap_mm(t, *o), move);
            });
            if (reaches) comes = std::max(comes, share(t));
        }
    }
    return v + kComesThere * comes;
}

double WarheadValues::next_now() const { return marker_ ? next(*marker_) : 0.0; }

const std::vector<WarheadValues::Spot>& WarheadValues::spots() const {
    if (spots_) return *spots_;
    spots_.emplace();
    const core::Unit* us = state_->find_unit(unit_);
    if (!weapon_ || us == nullptr || later_turns(*state_) == 0) return *spots_;
    // The candidates: each enemy unit's centroid and its first, middle and last models, the middle of each two enemy units
    // close enough for one spot, and each objective; then rings round the best few.
    std::vector<Position> at;
    std::vector<Position> centres;
    for (const core::Unit& t : state_->units) {
        if (t.side == us->side || t.models.empty()) continue;
        centres.push_back(centroid(t));
        at.push_back(centres.back());
        for (const std::size_t i : {std::size_t{0}, t.models.size() / 2, t.models.size() - 1}) at.push_back(t.models[i].position);
    }
    for (std::size_t i = 0; i < centres.size(); ++i) {
        for (std::size_t j = i + 1; j < centres.size(); ++j) {
            if (core::centre_distance(centres[i], centres[j]) > core::inches_to_mm(kPairIn)) continue;
            at.push_back(Position{0.5f * (centres[i].x + centres[j].x), 0.5f * (centres[i].y + centres[j].y), 0.0f});
        }
    }
    if (state_->mission) {
        for (const core::ObjectiveArea& o : state_->mission->objectives) at.push_back(o.centre);
    }
    // Wholly on the battlefield (a 40 mm marker), and not where the marker is ("anywhere else").
    const float edge = core::inches_to_mm(1.0f);
    std::vector<Spot> found;
    const auto consider = [&](Position p) {
        p.x = std::clamp(p.x, edge, std::max(edge, state_->battlefield.width_mm - edge));
        p.y = std::clamp(p.y, edge, std::max(edge, state_->battlefield.depth_mm - edge));
        p.z = 0.0f;
        if (marker_ && core::centre_distance(p, *marker_) <= core::inches_to_mm(0.5f)) return;
        if (std::any_of(found.begin(), found.end(), [&p](const Spot& f) { return f.position == p; })) return;
        if (const double v = next(p); v > 0.0) found.push_back(Spot{p, v});
    };
    const auto best_first = [&found] {
        std::stable_sort(found.begin(), found.end(), [](const Spot& a, const Spot& b) { return a.value > b.value; });
    };
    for (const Position& p : at) consider(p);
    best_first();
    const std::vector<Spot> top(found.begin(), found.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(3, found.size())));
    for (const Spot& s : top) {
        for (const float r_in : {2.0f, 4.0f}) {
            const float r = core::inches_to_mm(r_in);
            for (std::size_t k = 0; k < client::kDirections16.size(); k += 2) {
                const client::UnitVector& d = client::kDirections16[k];
                consider(Position{s.position.x + r * d.x, s.position.y + r * d.y, 0.0f});
            }
        }
    }
    best_first();
    if (found.size() > kSpotsKept) found.resize(kSpotsKept);
    *spots_ = std::move(found);
    return *spots_;
}

double WarheadValues::gain() const { return spots().empty() ? 0.0 : spots().front().value - next_now(); }

double WarheadValues::held() const {
    return kWarheadKept * std::max({0.0, next_now(), spots().empty() ? 0.0 : spots().front().value});
}

// ---- the decisions ----

std::optional<PolicyResult> decide_target_marker(analysis::OddsCache& cache, const GameState& state, core::Side side,
                                                 const std::vector<GameAction>& legal) {
    if (!state.pending) return std::nullopt;
    if (std::holds_alternative<core::decision::UseStratagems>(state.pending->kind)) {
        for (const GameAction& a : legal) {
            const std::optional<core::UnitId> unit = marker_use(state, a);
            if (!unit) continue;
            const WarheadValues values(cache, state, *unit);
            if (!(values.gain() > kMarkerMinGain)) continue;
            const auto& r = std::get<core::action::UseRule>(a);
            return single(a, core::record_name(state, r.record) + ": " + client::unit_display_name(state, *unit) +
                                 " marks a spot worth " + share_text(values.spots().front().value) + " next turn (its marker's: " +
                                 share_text(values.next_now()) + "; D-241)");
        }
        return std::nullopt;
    }
    const std::optional<core::UnitId> unit = placing_unit(state);
    if (!unit) return std::nullopt;
    const WarheadValues values(cache, state, *unit);
    for (const WarheadValues::Spot& s : values.spots()) {
        const GameAction a = core::action::PlaceMarker{s.position};
        if (!core::validate_action(state, side, a).ok()) continue;
        return single(a, "The marker of " + client::unit_display_name(state, *unit) +
                             " goes where its missile is worth the most next turn (" + share_text(s.value) + "; D-241)");
    }
    return std::nullopt;
}

std::optional<PolicyResult> marker_shoot(analysis::OddsCache& cache, const GameState& state,
                                         const std::vector<GameAction>& legal) {
    for (const GameAction& a : legal) {
        const auto* shoot = std::get_if<core::action::Shoot>(&a);
        const core::Unit* u = shoot != nullptr && shoot->shots.empty() ? state.find_unit(shoot->unit) : nullptr;
        if (u == nullptr || !core::places_target_marker(state, *u)) continue;
        if (!(WarheadValues(cache, state, u->id).gain() > kMarkerMinGain)) continue;
        return single(a, client::unit_display_name(state, u->id) +
                             " is selected to shoot with no weapon, to place or move its target marker (D-240, D-241)");
    }
    return std::nullopt;
}

bool is_target_marker_answer(const GameState& state, const GameAction& answer) {
    return marker_use(state, answer).has_value() ||
           (std::holds_alternative<core::action::PlaceMarker>(answer) && placing_unit(state).has_value());
}

std::optional<std::vector<GameAction>> without_target_marker_uses(const GameState& state,
                                                                  const std::vector<GameAction>& legal) {
    const auto is_use = [&state](const GameAction& a) { return marker_use(state, a).has_value(); };
    if (std::none_of(legal.begin(), legal.end(), is_use)) return std::nullopt;
    std::vector<GameAction> out;
    for (const GameAction& a : legal) {
        if (!is_use(a)) out.push_back(a);
    }
    return out;
}

WarheadMoveTerms warhead_move_terms(analysis::OddsCache& cache, const GameState& state, core::UnitId unit) {
    WarheadMoveTerms t;
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr || !unspent_warhead(*u) || !core::has_target_marker_rule(state, *u)) return t;
    const WarheadValues values(cache, state, unit);
    t.stationary = std::max(0.0, values.now() - values.held());
    t.cannot_shoot = -kWarheadKept * std::max(0.0, values.gain());
    return t;
}

double warhead_move_term(const WarheadMoveTerms& terms, core::MoveType type, double action) {
    if (type == core::MoveType::Advance || type == core::MoveType::FallBack) return terms.cannot_shoot;
    const double shoots = type == core::MoveType::RemainStationary ? terms.stationary : 0.0;
    return action > 0.0 ? std::max(terms.cannot_shoot, shoots - action) : shoots;
}

std::vector<WarheadThreat> warhead_threats(analysis::OddsCache& cache, const GameState& state, const core::Unit& unit) {
    std::vector<WarheadThreat> out;
    // The Movement phase of whose turn it is: `unit` can move in the enemy's too (a rule's move, an arrival).
    const bool moving = core::phase_of(state.flow.stage) == core::Phase::Movement;
    const bool our_turn = core::turn_side(state) == unit.side;
    for (const core::RuleMarker& m : state.markers) {
        const core::Unit* owner = m.unit ? state.find_unit(*m.unit) : nullptr;
        if (owner == nullptr || owner->models.empty() || owner->id == unit.id || core::target_marker(state, *owner) != &m) continue;
        const WarheadValues values(cache, state, owner->id);
        if (!values.armed()) continue;
        double cost = 0.0;
        if (owner->side == unit.side) {
            // Fired in this turn's Shooting phase, if it is ours, unless its unit has moved.
            const bool moved = owner->phase_flags.selected_to_move && !owner->turn_flags.remained_stationary;
            if (moved || !our_turn || !moving) continue;
            cost = std::min(values.share(unit), std::max(0.0, values.now(unit.id) - values.held()));
        } else if (later_turns(state) > 0 || state.flow.turn_in_round == 0 || (!our_turn && moving)) {
            cost = kEnemyFires * values.share(unit);
        }
        if (cost > 0.0) out.push_back(WarheadThreat{m.position, cost});
    }
    return out;
}

}  // namespace wh40k::ai::normal
