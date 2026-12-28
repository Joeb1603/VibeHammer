// M168b (D-175): the long tail's forms in play: units a rule adds to the army or sets up (place_unit, with the rule's
// set-up decision), markers (place_marker, a marker's removal), detonations (Floating Death), models added to a unit
// (Split), a destroyed model set back up (Chirurgeon), a datasheet switched (Horrors are Pink), a Leader attached in play
// (Falsehood), datasheet abilities lent (Soul Link), a rule's shooting and charge out of phase (Guns Blazing, Merciless
// Pursuit), attacks cancelled or dropped (Seed Spore Mines, Formless Horror) and an arrival denied (Psychostatic
// Disruption). A unit or model added takes new ids from ArmyRulesState (copy on write: every other copy of the state
// keeps its own value).

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/data/record_attachments.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/pose.hpp"
#include "core/geometry/units.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/charge.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

namespace {

const RecordEffect& running_effect(const GameState& state) {
    const RuleResolution& res = *state.flow.rule_running;
    return state.army_rules->records.at(res.rule.record).effects.at(res.rule.effect);
}

template <typename T>
const T* running_step(const GameState& state) {
    if (!state.flow.rule_running || !state.army_rules) return nullptr;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = running_effect(state);
    if (res.step >= e.steps.size()) return nullptr;
    return std::get_if<T>(&e.steps[res.step]);
}

void step_on(RuleResolution& res) {
    res.step += 1;
    res.started = false;
    res.owed.clear();
}

bool alive(const GameState& state, UnitId id) {
    const Unit* u = state.find_unit(id);
    return u != nullptr && !is_destroyed(*u);
}

void insert_sorted(std::vector<Unit>& list, Unit unit) {
    const UnitId id = unit.id;
    const auto at = std::upper_bound(list.begin(), list.end(), id, [](UnitId v, const Unit& u) { return v < u.id; });
    list.insert(at, std::move(unit));
}

std::optional<Unit> take_unit(std::vector<Unit>& list, UnitId id) {
    const auto it = std::find_if(list.begin(), list.end(), [id](const Unit& u) { return u.id == id; });
    if (it == list.end()) return std::nullopt;
    Unit u = std::move(*it);
    list.erase(it);
    return u;
}

// Copy on write: `edit` changes a copy of the army rules, which then replaces the shared value.
template <typename F>
void edit_rules(GameState& state, F&& edit) {
    ArmyRulesState copy = *state.army_rules;
    edit(copy);
    state.army_rules = std::move(copy);
}

const UnitTemplate* find_template(const GameState& state, Side side, const std::string& key) {
    for (const UnitTemplate& t : state.army_rules->templates) {
        if (t.side == side && t.key == key) return &t;
    }
    return nullptr;
}

// A unit added to the army from a template: new ids, its first `models` models (0: all), its attachments renumbered.
std::optional<UnitId> spawn_unit(GameState& state, Side side, const std::string& key, int models, bool reserves,
                                 const std::string& rule, Events& events) {
    const UnitTemplate* t = find_template(state, side, key);
    if (t == nullptr || t->unit.models.empty()) return std::nullopt;
    Unit u = t->unit;
    const std::vector<RecordAttachment> attachments = t->attachments;
    u.side = side;
    if (models > 0 && static_cast<std::size_t>(models) < u.models.size()) u.models.resize(static_cast<std::size_t>(models));
    std::vector<std::pair<ModelId, ModelId>> renamed;
    edit_rules(state, [&](ArmyRulesState& r) {
        u.id = UnitId{r.next_unit++};
        for (Model& m : u.models) {
            const ModelId old = m.id;
            m.id = ModelId{r.next_model++};
            renamed.emplace_back(old, m.id);
        }
        for (RecordAttachment a : attachments) {
            a.unit = u.id;
            a.side = side;
            std::vector<ModelId> mapped;
            for (const ModelId m : a.models) {
                for (const auto& [from, to] : renamed) {
                    if (from == m) mapped.push_back(to);
                }
            }
            if (!a.models.empty() && mapped.empty()) continue;
            a.models = std::move(mapped);
            r.attachments.push_back(std::move(a));
        }
    });
    // Its models' grants name their source models by the template's ids (19.04): the new ones.
    for (Model& m : u.models) {
        for (GrantedRule& g : m.granted) {
            std::vector<ModelId> sources;
            for (const ModelId s : g.sources) {
                for (const auto& [from, to] : renamed) {
                    if (from == s) sources.push_back(to);
                }
            }
            g.sources = std::move(sources);
        }
    }
    // Rules Appendix: its Starting Strength is its models as added; its starting wounds count only with points (D-076).
    u.starting_strength = static_cast<int>(u.models.size());
    u.turn_flags = UnitTurnFlags{};
    u.phase_flags = UnitPhaseFlags{};
    const UnitId id = u.id;
    insert_sorted(reserves ? state.reserves : state.undeployed, std::move(u));
    events.push_back(event::UnitAddedToArmy{rule, id, side, reserves});
    return id;
}

// A unit added that is not set up after all: out of the army, with its attachments.
void unspawn_unit(GameState& state, UnitId id) {
    (void)take_unit(state.undeployed, id);
    edit_rules(state, [id](ArmyRulesState& r) {
        std::erase_if(r.attachments, [id](const RecordAttachment& a) { return a.unit == id; });
    });
}

// 19.01 in play (Falsehood): `leader`'s unit joins `bodyguard` as its Leader part (its models after the bodyguard's),
// with its attachments and persisting effects.
void attach_leader(GameState& state, UnitId leader, UnitId bodyguard, const std::string& rule, Events& events) {
    std::optional<Unit> l = take_unit(state.units, leader);
    Unit* b = state.find_unit(bodyguard);
    if (!l || b == nullptr) {
        if (l) insert_sorted(state.units, std::move(*l));
        return;
    }
    AttachedUnit part;
    part.role = AttachedRole::Leader;
    part.name = l->name;
    part.faction_keywords = l->faction_keywords;
    part.keywords = l->keywords;
    part.abilities = l->abilities;
    part.points = l->points;
    part.starting_wounds = l->starting_wounds;
    for (const Model& m : l->models) part.models.push_back(m.id);
    b->models.insert(b->models.end(), l->models.begin(), l->models.end());
    b->points += l->points;
    b->starting_wounds += l->starting_wounds;
    b->starting_strength += static_cast<int>(l->models.size());
    b->attached.push_back(std::move(part));
    edit_rules(state, [&](ArmyRulesState& r) {
        for (RecordAttachment& a : r.attachments) {
            if (a.unit != leader) continue;
            a.unit = bodyguard;
            if (a.models.empty()) a.models = b->attached.back().models;  // 19.04: still the leader's own
        }
    });
    for (ActiveRuleEffect& x : state.rule_effects) {
        if (x.unit == leader) x.unit = bodyguard;
    }
    events.push_back(event::LeaderAttached{rule, leader, bodyguard});
}

}  // namespace

// The enemy units within Engagement Range of a model as it stood (Falsehood's destroyed model).
std::vector<UnitId> engaged_with_model(const GameState& state, const Model& m, Side side) {
    std::vector<UnitId> out;
    for (const Unit& e : state.units) {
        if (e.side == side || is_destroyed(e)) continue;
        for (const Model& x : e.models) {
            if (within(base_distance(pose_of(m), pose_of(x)), kEngagementRangeMm)) {
                out.push_back(e.id);
                break;
            }
        }
    }
    return out;
}

namespace {

// The markers of `side` named `name` that unit `u` is wholly within `mm` of (by index).
std::vector<std::uint32_t> markers_holding(const GameState& state, const Unit& u, Side side, const std::string& name,
                                           float mm) {
    std::vector<std::uint32_t> out;
    for (std::uint32_t k = 0; k < state.markers.size(); ++k) {
        const RuleMarker& mk = state.markers[k];
        if (mk.side != side || mk.name != name) continue;
        const BasePose pose{mk.position, Base{BaseShape::Round, mk.diameter_mm, 0.0f}, 0.0f};
        if (!u.models.empty() && std::all_of(u.models.begin(), u.models.end(), [&](const Model& m) {
                return wholly_within_of(pose_of(m), pose, mm);
            })) {
            out.push_back(k);
        }
    }
    return out;
}

void place_models(Unit& unit, const action::DeployUnit& a) {
    for (const ModelPlacement& p : a.models) {
        Model* m = find_model(unit, p.model);
        if (m == nullptr) continue;
        m->position = p.position;
        m->facing_deg = m->base.shape == BaseShape::Round ? 0.0f : footprint_facing_deg(p.facing_deg);
    }
}

// ---- detonate (Floating Death) ----

std::vector<UnitId> detonate_candidates(const GameState& state, const Unit& u, ModelId model, float mm) {
    std::vector<UnitId> out;
    const Model* m = find_model(u, model);
    if (m == nullptr) return out;
    for (const Unit& e : state.units) {
        if (e.side == u.side || is_destroyed(e)) continue;
        for (const Model& x : e.models) {
            if (within(base_distance(pose_of(*m), pose_of(x)), mm)) {
                out.push_back(e.id);
                break;
            }
        }
    }
    return out;
}

// ---- add_models (Split), set back up (Chirurgeon): a model set up by the engine ----

// The legal spot nearest `near` for `model` joining `unit` (app 01.02.03's checks: wholly on the battlefield, not on a
// model or a Light or Dense feature, in coherency with the unit's models), not within Engagement Range of an enemy model
// when `unengaged`: rings of 1/4" round `near`, out to 12".
std::optional<Position> nearest_spot(const GameState& state, UnitId unit, Model model, const Position& near,
                                     bool unengaged) {
    const Unit* u = state.find_unit(unit);
    if (u == nullptr) return std::nullopt;
    const float step = inches_to_mm(0.25f);
    for (int ring = 0; ring <= 48; ++ring) {
        const float r = static_cast<float>(ring) * step;
        const int points = ring == 0 ? 1 : std::max(8, static_cast<int>(std::ceil(6.2831853f * r / step)));
        for (int k = 0; k < points; ++k) {
            model.position = point_around(near, r, 360.0 * k / points);
            model.facing_deg = 0.0f;
            if (set_back_up_problem(state, unit, model)) continue;
            if (unengaged) {
                bool engaged = false;
                for (const Unit& e : state.units) {
                    if (e.side == u->side || engaged) continue;
                    for (const Model& x : e.models) {
                        if (within(base_distance(pose_of(model), pose_of(x)), kEngagementRangeMm)) engaged = true;
                    }
                }
                if (engaged) continue;
            }
            return model.position;
        }
    }
    return std::nullopt;
}

bool is_phase_end_stage(Stage s) {
    return s == Stage::EndOfCommandPhase || s == Stage::EndOfMovementPhase || s == Stage::EndOfShootingPhase ||
           s == Stage::EndOfChargePhase || s == Stage::EndOfFightPhase;
}

}  // namespace

// ---- place_unit ----

std::optional<PendingDecision> place_unit_decision(const GameState& state) {
    const RecordPlaceUnit* p = running_step<RecordPlaceUnit>(state);
    if (p == nullptr) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    if (!res.started) {
        // A random number of models: its dice first (the rule's player's, D-095).
        if (p->what == PlaceWhat::Datasheet && !p->per_model && !p->models.is_fixed() && !res.distance &&
            res.rule.unit && alive(state, *res.rule.unit)) {
            return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, *res.rule.unit}};
        }
        return std::nullopt;
    }
    if (res.placing && !p->at_destroyed && find_undeployed(state, *res.placing) != nullptr) {
        return PendingDecision{res.rule.side, decision::SetUpByRule{res.rule.record, *res.placing}};
    }
    return std::nullopt;
}

void roll_place_unit_models(GameState& state, DiceSource& dice, Events& events) {
    RuleResolution& res = *state.flow.rule_running;
    const RecordPlaceUnit& p = *running_step<RecordPlaceUnit>(state);
    const CharacteristicRoll r = roll_characteristic(dice, p.models);
    res.distance = r.value;
    events.push_back(event::RuleDiceRolled{record_name(state, res.rule.record), res.rule.side, res.rule.unit, r.dice,
                                           r.value, 0, false});
}

bool place_unit_progress(GameState& state, Events& events) {
    const RecordPlaceUnit* step = running_step<RecordPlaceUnit>(state);
    if (step == nullptr) return false;
    const RecordPlaceUnit p = *step;
    RuleResolution& res = *state.flow.rule_running;
    const std::string name = record_name(state, res.rule.record);
    if (res.started) {
        res.placing.reset();  // set up (or the unit left meanwhile)
        step_on(res);
        return true;
    }
    res.started = true;
    switch (p.what) {
        case PlaceWhat::Datasheet: {
            int n = 1;
            if (p.per_model) {
                const Unit* src = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
                n = src == nullptr ? 0 : static_cast<int>(src->models.size());
            } else {
                n = p.models.is_fixed() ? p.models.fixed_value() : res.distance.value_or(0);
            }
            if (n <= 0) {
                step_on(res);
                return true;
            }
            const std::optional<UnitId> id = spawn_unit(state, res.rule.side, p.datasheet, n, p.reserves, name, events);
            if (!id || p.reserves) {
                step_on(res);
                return true;
            }
            res.placing = *id;
            return true;
        }
        case PlaceWhat::Copy: {
            // "Add a new unit to your army identical to your destroyed unit, in Strategic Reserves, at its Starting
            // Strength" (its bodyguard part: the template built with the game).
            if (res.rule.unit) {
                (void)spawn_unit(state, res.rule.side, "copy:" + std::to_string(res.rule.unit->v), 0, true, name, events);
            }
            step_on(res);
            return true;
        }
        case PlaceWhat::Subject:
            break;
    }
    if (!res.rule.unit) {
        step_on(res);
        return true;
    }
    const UnitId id = *res.rule.unit;
    if (p.at_destroyed && !res.destroyed_at) {
        step_on(res);  // no model was destroyed for it
        return true;
    }
    if (p.again) {
        // Removed from the battlefield and set up again: the markers it stood by ("another Tunnel Marker").
        const Unit* u = state.find_unit(id);
        if (u == nullptr || is_destroyed(*u)) {
            step_on(res);
            return true;
        }
        if (!p.marker.empty()) {
            res.markers_before = markers_holding(state, *u, res.rule.side, p.marker, inches_to_mm(static_cast<float>(p.marker_in)));
        }
        insert_sorted(state.undeployed, *take_unit(state.units, id));
    } else if (std::optional<Unit> r = take_unit(state.reserves, id)) {
        insert_sorted(state.undeployed, std::move(*r));
    } else {
        step_on(res);  // not in Reserves (any more)
        return true;
    }
    res.placing = id;
    if (p.at_destroyed) {
        // Placed by the engine, as close as possible to where the destroyed model was (TODO(if-possible): the scan's
        // nearest formation spot).
        const Side side = res.rule.side;
        if (std::optional<action::DeployUnit> a = propose_set_up(state, id)) {
            rule_set_up(state, side, *a, events);
        } else {
            rule_not_set_up(state, side, id, events);
        }
    }
    return true;
}

void rule_set_up(GameState& state, Side side, const action::DeployUnit& a, Events& events) {
    const RecordPlaceUnit p = *running_step<RecordPlaceUnit>(state);
    RuleResolution& res = *state.flow.rule_running;
    const std::string name = record_name(state, res.rule.record);
    Unit& unit = move_onto_battlefield(state, state.undeployed, a.unit);
    place_models(unit, a);
    unit.turn_flags.set_up_this_turn = true;  // 24.16 [HEAVY]: set up this turn
    if (any_record(state, &RuleRecord::reads_set_up_phase)) unit.phase_flags.set_up = true;  // M207 (D-237)
    mark_moved(state, unit);                  // 21.02 "has not moved this phase"
    events.push_back(event::UnitSetUpByRule{name, a.unit, side});
    res.placing.reset();
    if (p.attach && !res.selected.empty()) attach_leader(state, a.unit, res.selected.front(), name, events);
    step_on(res);
    // 20.04 / D-165 T5: a unit set up from Reserves by a rule is set up on the battlefield from Reserves.
    const bool from_reserves = p.what == PlaceWhat::Subject && !p.again && !p.attach;
    // Codex review (D-175 section 14): 20.04's AFTER MOVING, as an ingress move's: in its player's Move Units step it
    // was selected to move (09.02), so it makes no other move this phase.
    if (from_reserves) {
        if (Unit* placed = state.find_unit(a.unit)) placed->phase_flags.selected_to_move = true;
    }
    // Own decision (D-175): its arrival ends a move, as an ingress move's set-up does (reserves.cpp): markers near it are
    // removed and ends_any_move fires. A new unit, or one set up again, ends none.
    if (from_reserves) any_move_ended(state, a.unit, events);
    if (from_reserves && trigger_in_play(state, RecordTrigger::SetUp)) {
        Trigger t;
        t.kind = RecordTrigger::SetUp;
        t.unit = a.unit;
        t.how = RecordSetUp::Reserves;
        (void)fire_trigger(state, t, events);
    }
}

void rule_not_set_up(GameState& state, Side side, UnitId unit, Events& events) {
    const RecordPlaceUnit p = *running_step<RecordPlaceUnit>(state);
    RuleResolution& res = *state.flow.rule_running;
    if (p.what != PlaceWhat::Subject) {
        unspawn_unit(state, unit);  // a unit added with no legal set-up is not added
    } else if (p.again) {
        (void)move_onto_battlefield(state, state.undeployed, unit);  // back where it was
    } else if (std::optional<Unit> u = take_unit(state.undeployed, unit)) {
        insert_sorted(state.reserves, std::move(*u));  // it stays in Reserves
    }
    events.push_back(event::UnitNotSetUp{unit, side});
    res.placing.reset();
    res.step = static_cast<std::uint32_t>(running_effect(state).steps.size());  // its later steps need it set up
    res.started = false;
}

bool rule_set_up_running(const GameState& state, UnitId unit) {
    return state.flow.rule_running && state.flow.rule_running->placing == unit &&
           running_step<RecordPlaceUnit>(state) != nullptr;
}

// D-004: the engine's proposal (or CannotSetUp when it finds none), then the template.
std::vector<GameAction> legal_for(const GameState& state, const decision::SetUpByRule& d) {
    std::vector<GameAction> out;
    if (std::optional<action::DeployUnit> a = propose_set_up(state, d.unit)) {
        out.push_back(std::move(*a));
    } else {
        out.push_back(action::CannotSetUp{d.unit});
    }
    out.push_back(action::DeployUnit{d.unit, {}});
    return out;
}

// ---- place_marker, a marker's removal ----

namespace {

// M210 (D-240, LA4): the marker a step with "replaces" moves: the one its unit has (none: it is placed).
RuleMarker* replaced_marker(GameState& state, const RuleResolution& res, const RecordPlaceMarker& p) {
    if (!p.replaces || !res.rule.unit) return nullptr;
    const auto it = std::find_if(state.markers.begin(), state.markers.end(), [&](const RuleMarker& m) {
        return m.side == res.rule.side && m.unit == res.rule.unit && m.name == p.name;
    });
    return it != state.markers.end() ? &*it : nullptr;
}

std::optional<std::string> marker_problem(const GameState& state, const RuleResolution& res, const RecordPlaceMarker& p,
                                          const Position& at) {
    const BasePose pose{at, Base{BaseShape::Round, p.diameter_mm, 0.0f}, 0.0f};
    const std::string tail = " (" + record_name(state, res.rule.record) + ")";
    const float r = 0.5f * p.diameter_mm;
    if (at.x - r < -EPS_MM || at.y - r < -EPS_MM || at.x + r > state.battlefield.width_mm + EPS_MM ||
        at.y + r > state.battlefield.depth_mm + EPS_MM) {
        return std::string("D-175: the marker is not wholly on the battlefield") + tail;
    }
    if (p.anywhere) {
        // M174 (D-187, TK1): anywhere on the battlefield ("that is not in your opponent's deployment zone": no part of it
        // within that zone, D-009).
        if (p.outside_opponent_zone && !more_than(pose_distance(zone_of(state, opponent(res.rule.side)), pose), 0.0f)) {
            return std::string("D-187: the marker is in the opponent's deployment zone") + tail;
        }
        // M210 (D-240): Adjust Target: "move that marker to anywhere else on the battlefield".
        if (p.replaces && std::any_of(state.markers.begin(), state.markers.end(), [&](const RuleMarker& m) {
                return m.side == res.rule.side && m.unit == res.rule.unit && m.name == p.name &&
                       within(centre_distance(m.position, at), 0.0f);
            })) {
            return std::string("D-240: the marker is moved to anywhere else, not where it is") + tail;
        }
        return std::nullopt;
    }
    const Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    if (u == nullptr || u->models.empty()) return std::string("D-175: the rule's unit is not on the battlefield") + tail;
    const float within_mm = inches_to_mm(static_cast<float>(p.within_in));
    if (std::none_of(u->models.begin(), u->models.end(),
                     [&](const Model& m) { return within(base_distance(pose, pose_of(m)), within_mm); })) {
        return "D-175: the marker is not within " + std::to_string(p.within_in) + "\" of " + unit_label(u->id) + tail;
    }
    const float keep = inches_to_mm(static_cast<float>(p.more_than_in));
    for (const Unit& e : state.units) {
        if (e.side == res.rule.side) continue;
        for (const Model& m : e.models) {
            if (!more_than(base_distance(pose, pose_of(m)), keep)) {
                return "D-175: the marker would be within " + std::to_string(p.more_than_in) + "\" of " +
                       unit_label(e.id) + tail;
            }
        }
    }
    return std::nullopt;
}

// The engine's spot: nearest the rule's unit's first model, on rings of 1/4".
// M174 (D-187, TK1): a marker set up anywhere: nearest the centre of the battlefield, on rings of 1".
std::optional<Position> marker_spot(const GameState& state, const RuleResolution& res, const RecordPlaceMarker& p) {
    if (p.anywhere) {
        const Position c{0.5f * state.battlefield.width_mm, 0.5f * state.battlefield.depth_mm, 0.0f};
        const float step = inches_to_mm(1.0f);
        const int rings = static_cast<int>(std::max(state.battlefield.width_mm, state.battlefield.depth_mm) / step);
        for (int ring = 0; ring <= rings; ++ring) {
            const float r = static_cast<float>(ring) * step;
            const int points = ring == 0 ? 1 : std::max(8, static_cast<int>(std::ceil(6.2831853f * r / step)));
            for (int k = 0; k < points; ++k) {
                const Position at = point_around(c, r, 360.0 * k / points);
                if (!marker_problem(state, res, p, at)) return at;
            }
        }
        return std::nullopt;
    }
    const Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    if (u == nullptr || u->models.empty()) return std::nullopt;
    const Position c = u->models.front().position;
    const float step = inches_to_mm(0.25f);
    const int rings = static_cast<int>((inches_to_mm(static_cast<float>(p.within_in)) + 0.5f * p.diameter_mm +
                                        circumscribed_radius(u->models.front().base) + 4.0f * step) / step);
    for (int ring = 0; ring <= rings; ++ring) {
        const float r = static_cast<float>(ring) * step;
        const int points = ring == 0 ? 1 : std::max(8, static_cast<int>(std::ceil(6.2831853f * r / step)));
        for (int k = 0; k < points; ++k) {
            const Position at = point_around(c, r, 360.0 * k / points);
            if (!marker_problem(state, res, p, at)) return at;
        }
    }
    return std::nullopt;
}

}  // namespace

std::optional<PendingDecision> place_marker_decision(const GameState& state) {
    const RecordPlaceMarker* p = running_step<RecordPlaceMarker>(state);
    if (p == nullptr) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    if (res.started || !res.rule.unit || !marker_spot(state, res, *p)) return std::nullopt;  // none legal: not placed
    return PendingDecision{res.rule.side, decision::PlaceMarker{res.rule.record, *res.rule.unit}};
}

bool place_marker_progress(GameState& state) {
    if (running_step<RecordPlaceMarker>(state) == nullptr) return false;
    step_on(*state.flow.rule_running);  // placed, or no legal spot (own decision: then none is placed)
    return true;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::PlaceMarker&) {
    std::vector<GameAction> out;
    const RecordPlaceMarker* p = running_step<RecordPlaceMarker>(state);
    if (p == nullptr) return out;
    if (std::optional<Position> at = marker_spot(state, *state.flow.rule_running, *p)) out.push_back(action::PlaceMarker{*at});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::PlaceMarker& a) {
    const RecordPlaceMarker* p = running_step<RecordPlaceMarker>(state);
    if (p == nullptr) return ValidationResult::failure("D-175: no marker is being placed");
    if (auto why = marker_problem(state, *state.flow.rule_running, *p, a.position)) return ValidationResult::failure(*why);
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::PlaceMarker& a, DiceSource&, Events& events) {
    const RecordPlaceMarker p = *running_step<RecordPlaceMarker>(state);
    RuleResolution& res = *state.flow.rule_running;
    if (p.replaces && res.rule.unit) {
        // M210 (D-240, LA4): its unit's Designate Target or Adjust Target this phase: it can't shoot its missile.
        if (Unit* u = state.find_unit(*res.rule.unit)) u->phase_flags.placed_marker = true;
        if (RuleMarker* old = replaced_marker(state, res, p)) {
            events.push_back(event::MarkerChanged{record_name(state, res.rule.record), side, p.name, old->position, true,
                                                  res.rule.unit});
            old->position = a.position;
            events.push_back(event::MarkerChanged{record_name(state, res.rule.record), side, p.name, a.position, false,
                                                  res.rule.unit});
            res.started = true;
            return;
        }
    }
    // M174 (D-187, TK1): an "own" marker is its unit's.
    state.markers.push_back(RuleMarker{side, p.name, a.position, p.diameter_mm, p.own ? res.rule.unit : std::nullopt});
    events.push_back(event::MarkerChanged{record_name(state, res.rule.record), side, p.name, a.position, false, res.rule.unit});
    res.started = true;
}

namespace {

// The markers of `rule` with a model of the enemy unit `u` within its distance are removed.
void remove_markers_near(GameState& state, const MarkerRemovalRule& rule, const Unit& u, Events& events) {
    if (std::any_of(rule.not_keywords.begin(), rule.not_keywords.end(),
                    [&u](const std::string& k) { return has_keyword(u, k); })) {
        return;
    }
    const float mm = inches_to_mm(static_cast<float>(rule.within_in));
    for (std::size_t k = 0; k < state.markers.size();) {
        const RuleMarker mk = state.markers[k];
        const BasePose pose{mk.position, Base{BaseShape::Round, mk.diameter_mm, 0.0f}, 0.0f};
        const bool near = mk.side != u.side && mk.name == rule.name &&
                          std::any_of(u.models.begin(), u.models.end(), [&](const Model& m) {
                              return within(base_distance(pose, pose_of(m)), mm);
                          });
        if (!near) {
            ++k;
            continue;
        }
        state.markers.erase(state.markers.begin() + static_cast<std::ptrdiff_t>(k));
        events.push_back(event::MarkerChanged{record_name(state, rule.record), mk.side, mk.name, mk.position, true, u.id});
    }
}

}  // namespace

void remove_markers_after_move(GameState& state, UnitId mover, Events& events) {
    if (state.markers.empty() || !records_in_play(state)) return;
    const Unit* u = state.find_unit(mover);
    if (u == nullptr || is_destroyed(*u)) return;
    for (const MarkerRemovalRule& rule : record_marker_removals(state, opponent(u->side))) {
        if (!rule.end_of_phase) remove_markers_near(state, rule, *u, events);
    }
}

void remove_markers_at_end_of_phase(GameState& state, Events& events) {
    if (state.markers.empty() || !records_in_play(state)) return;
    for (const Side side : {Side::A, Side::B}) {
        for (const MarkerRemovalRule& rule : record_marker_removals(state, side)) {
            if (!rule.end_of_phase) continue;
            for (const Unit& u : state.units) {
                if (u.side != side && !is_destroyed(u)) remove_markers_near(state, rule, u, events);
            }
        }
    }
}

void any_move_ended(GameState& state, UnitId unit, Events& events, std::optional<MoveType> move) {
    if (!records_in_play(state)) return;
    remove_markers_after_move(state, unit, events);
    if (!trigger_in_play(state, RecordTrigger::EndsAnyMove)) return;
    Trigger t;
    t.kind = RecordTrigger::EndsAnyMove;
    t.unit = unit;
    t.move = move;  // M203 (D-233, CN5)
    (void)fire_trigger(state, t, events);
}

std::vector<UnitId> moved_over_units(const GameState& state, const MoveInProgress& move) {
    std::vector<UnitId> out;
    if (!records_in_play(state)) return out;
    const bool reads = std::any_of(state.army_rules->records.begin(), state.army_rules->records.end(), [](const RuleRecord& r) {
        return std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
            return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                const auto* s = std::get_if<RecordSelect>(&st);
                return s != nullptr && s->units.moved_over;
            });
        });
    });
    const Unit* u = state.find_unit(move.unit);
    if (!reads || u == nullptr) return out;
    constexpr float kStepMm = MM_PER_INCH / 4.0f;  // own decision (D-175): the path sampled every 1/4"
    for (const Unit& other : state.units) {
        if (other.side == u->side || is_destroyed(other)) continue;
        const bool over = std::any_of(move.paths.begin(), move.paths.end(), [&](const ModelPath& p) {
            const Model* m = find_model(*u, p.model);
            if (m == nullptr) return false;
            for (std::size_t i = 1; i < p.points.size(); ++i) {
                const Position a = p.points[i - 1];
                const Position b = p.points[i];
                const float len = std::hypot(b.x - a.x, b.y - a.y);
                const int steps = std::max(1, static_cast<int>(std::ceil(len / kStepMm)));
                for (int k = 0; k <= steps; ++k) {
                    const float f = static_cast<float>(k) / static_cast<float>(steps);
                    const BasePose at{Position{a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f}, m->base, m->facing_deg};
                    for (const Model& e : other.models) {
                        if (bases_overlap(at, pose_of(e))) return true;
                    }
                }
            }
            return false;
        });
        if (over) out.push_back(other.id);
    }
    return out;
}

// ---- detonate (Floating Death) ----

std::optional<PendingDecision> detonate_decision(const GameState& state) {
    const RecordDetonate* d = running_step<RecordDetonate>(state);
    if (d == nullptr) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    if (!res.started || res.detonating.empty() || !res.rule.unit) return std::nullopt;
    if (res.selected.empty()) {
        const Unit* u = state.find_unit(*res.rule.unit);
        if (u == nullptr) return std::nullopt;
        std::vector<UnitId> c = detonate_candidates(state, *u, res.detonating.front(), inches_to_mm(static_cast<float>(d->within_in)));
        if (c.size() < 2) return std::nullopt;  // one: no choice (progress)
        return PendingDecision{res.rule.side,
                               decision::SelectRuleTargets{res.rule.record, res.rule.effect, res.rule.unit, std::move(c), 1}};
    }
    if (!res.doomed.empty() && res.faces.empty() && alive(state, res.selected.front())) {
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, res.selected.front()}};
    }
    return std::nullopt;
}

bool detonate_running(const GameState& state) { return running_step<RecordDetonate>(state) != nullptr; }

void detonate_selected(GameState& state, UnitId target) { state.flow.rule_running->selected = {target}; }

void roll_detonation(GameState& state, DiceSource& dice, Events& events) {
    const RecordDetonate& d = *running_step<RecordDetonate>(state);
    RuleResolution& res = *state.flow.rule_running;
    const int face = dice.roll_d6();
    res.faces = {face};
    res.row.reset();
    for (std::uint32_t k = 0; k < d.table.size(); ++k) {
        if (face >= d.table[k].from && face <= d.table[k].to) res.row = k;
    }
    event::RuleDiceRolled rolled{record_name(state, res.rule.record), res.rule.side, res.selected.front(), {face}, 0, 0, false};
    rolled.row = res.row;
    events.push_back(std::move(rolled));
}

bool detonate_progress(GameState& state, Events& events) {
    const RecordDetonate* dp = running_step<RecordDetonate>(state);
    if (dp == nullptr) return false;
    const RecordDetonate d = *dp;
    RuleResolution& res = *state.flow.rule_running;
    const float mm = inches_to_mm(static_cast<float>(d.within_in));
    const Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    if (!res.started) {
        res.started = true;
        res.detonating.clear();
        if (u != nullptr) {
            for (const Model& m : u->models) {
                if (!detonate_candidates(state, *u, m.id, mm).empty()) res.detonating.push_back(m.id);
            }
        }
        return true;
    }
    if (res.detonating.empty()) {
        step_on(res);
        return true;
    }
    const ModelId model = res.detonating.front();
    const auto next_model = [&res]() {
        res.detonating.erase(res.detonating.begin());
        res.selected.clear();
        res.doomed.clear();
        res.faces.clear();
        res.row.reset();
        res.success = false;
    };
    if (res.selected.empty()) {
        const std::vector<UnitId> c = u == nullptr ? std::vector<UnitId>{} : detonate_candidates(state, *u, model, mm);
        if (c.empty()) {
            next_model();  // gone, or no enemy unit within range any more
            return true;
        }
        res.selected = {c.front()};  // one: no choice
        return true;
    }
    if (res.doomed.empty()) {
        // "That model in this unit is destroyed": a normal destruction (its own rules trigger), then the D6.
        Unit* w = state.find_unit(*res.rule.unit);
        const auto it = w == nullptr ? std::vector<Model>::iterator{}
                                     : std::find_if(w->models.begin(), w->models.end(), [model](const Model& m) { return m.id == model; });
        if (w == nullptr || it == w->models.end()) {
            next_model();
            return true;
        }
        const Unit before = *w;
        w->models.erase(it);
        res.doomed = {model};
        model_destroyed(state, before, model, events);
        const Unit* now = state.find_unit(before.id);
        if (now != nullptr && is_destroyed(*now)) unit_destroyed(state, before.id, std::nullopt, true, events, find_model(before, model));
        return true;
    }
    if (res.faces.empty()) {
        next_model();  // its target left the battlefield before the roll
        return true;
    }
    if (!res.success) {
        res.success = true;
        const UnitId target = res.selected.front();
        if (res.row && d.table[*res.row].mortal_wounds && alive(state, target)) {
            const RecordMortalWounds& mw = *d.table[*res.row].mortal_wounds;
            res.wounded = target;  // 06.02
            res.mortal_rolled = mw.amount.is_fixed();
            res.mortal_wounds = res.mortal_rolled ? mw.amount.fixed_value() : 0;
        }
        return true;
    }
    next_model();
    return true;
}

const RecordMortalWounds* detonation_mortal_wounds(const GameState& state) {
    const RecordDetonate* d = running_step<RecordDetonate>(state);
    if (d == nullptr || !state.flow.rule_running->row) return nullptr;
    const auto& mw = d->table.at(*state.flow.rule_running->row).mortal_wounds;
    return mw ? &*mw : nullptr;
}

// ---- add_models (Split) ----

namespace {

const RecordAddRow* add_row(const GameState& state, const RecordAddModels& a) {
    const RuleResolution& res = *state.flow.rule_running;
    if (!res.rule.about_model) return nullptr;
    for (const RecordAddRow& r : a.rows) {
        if (r.type == res.rule.about_model->type_name) return &r;
    }
    return nullptr;
}

}  // namespace

std::optional<PendingDecision> add_models_decision(const GameState& state) {
    const RecordAddModels* a = running_step<RecordAddModels>(state);
    if (a == nullptr) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    // "if this unit is not destroyed, roll one D6 for that model" (the rule's player's, D-095).
    if (!res.faces.empty() || !res.rule.unit || !alive(state, *res.rule.unit) || add_row(state, *a) == nullptr) {
        return std::nullopt;
    }
    return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, *res.rule.unit}};
}

bool add_models_running(const GameState& state) { return running_step<RecordAddModels>(state) != nullptr; }

void roll_add_models(GameState& state, DiceSource& dice, Events& events) {
    const RecordAddModels& a = *running_step<RecordAddModels>(state);
    RuleResolution& res = *state.flow.rule_running;
    const int face = dice.roll_d6();
    res.faces = {face};
    events.push_back(event::RuleDiceRolled{record_name(state, res.rule.record), res.rule.side, res.rule.unit, {face}, 0,
                                           a.on, face >= a.on});
}

bool add_models_progress(GameState& state, Events& events) {
    const RecordAddModels* ap = running_step<RecordAddModels>(state);
    if (ap == nullptr) return false;
    const RecordAddModels a = *ap;
    RuleResolution& res = *state.flow.rule_running;
    const RecordAddRow* row = add_row(state, a);
    if (row == nullptr || res.faces.empty() || res.faces.front() < a.on || !res.rule.unit || !alive(state, *res.rule.unit)) {
        res.faces.clear();
        step_on(res);
        return true;
    }
    const RecordAddRow r = *row;
    const UnitId unit = *res.rule.unit;
    const std::string name = record_name(state, res.rule.record);
    const Position near = res.rule.about_model->position;
    const ModelTemplate* t = nullptr;
    for (const ModelTemplate& m : state.army_rules->model_templates) {
        if (m.unit == unit && m.model.type_name == r.add) t = &m;
    }
    if (t != nullptr) {
        const Model proto = t->model;
        for (int k = 0; k < r.count; ++k) {
            // Own decision (D-175): set up by the engine, at the legal spot nearest where the destroyed model was, not
            // within Engagement Range of an enemy model.
            const std::optional<Position> at = nearest_spot(state, unit, proto, near, true);
            if (!at) break;
            Model m = proto;
            m.position = *at;
            m.facing_deg = 0.0f;
            edit_rules(state, [&m](ArmyRulesState& rules) { m.id = ModelId{rules.next_model++}; });
            Unit& u = *state.find_unit(unit);
            u.models.push_back(m);
            // Its unit's attachments that name models cover the new model too (22.04's bearers excepted: none of the
            // datasheet's).
            edit_rules(state, [&](ArmyRulesState& rules) {
                for (RecordAttachment& x : rules.attachments) {
                    if (x.unit == unit && !x.models.empty() && rules.records.at(x.record).key.kind != RuleKind::Enhancement) {
                        x.models.push_back(m.id);
                    }
                }
            });
            rewrite_unit_grants(state, unit, {});  // the new model's grants, as its unit's models have them (D-148)
            events.push_back(event::ModelAdded{name, unit, m.id, m.type_name, m.position});
        }
    }
    res.faces.clear();
    step_on(res);
    return true;
}

// ---- set back up (Chirurgeon, Delightful Agonies) ----

void queue_set_back_up(GameState& state, const Unit& before, const Model& model) {
    if (!records_in_play(state)) return;
    for (const SetBackUpRule& r : record_set_back_ups(state, before, model)) {
        // "The first time": its limit (once per battle) is spent as it is queued.
        const RuleUse use{r.record, r.effect, before.side, before.id, r.limit};
        if (r.limit != RuleLimit::None) {
            if (std::find(state.rule_uses.begin(), state.rule_uses.end(), use) != state.rule_uses.end()) continue;
            state.rule_uses.push_back(use);
        }
        state.flow.set_back_ups.push_back(SetBackUpEntry{r.record, before.id, model, r.on, r.wounds, r.wounds_dice});
        return;
    }
}

std::optional<PendingDecision> set_back_up_decision(const GameState& state) {
    if (state.flow.set_back_ups.empty() || !is_phase_end_stage(state.flow.stage)) return std::nullopt;
    const SetBackUpEntry& e = state.flow.set_back_ups.front();
    const Unit* u = find_unit_anywhere(state, e.unit);
    if (u == nullptr) return std::nullopt;
    return PendingDecision{u->side, decision::RollDice{RollKind::SetBackUp, e.unit}};
}

bool set_back_up_pending(const GameState& state) {
    return !state.flow.set_back_ups.empty() && is_phase_end_stage(state.flow.stage);
}

void set_back_up_lapses(GameState& state) { state.flow.set_back_ups.erase(state.flow.set_back_ups.begin()); }

void make_set_back_up_roll(GameState& state, DiceSource& dice, Events& events) {
    const SetBackUpEntry e = state.flow.set_back_ups.front();
    state.flow.set_back_ups.erase(state.flow.set_back_ups.begin());
    const int face = dice.roll_d6();
    event::ModelSetBackUp ev{record_name(state, e.record), e.unit, e.model.id, face, e.on, false, e.model.position};
    Unit* u = state.find_unit(e.unit);
    if (face >= e.on && u != nullptr) {
        Model m = e.model;
        // "with its full wounds remaining" (M176, D-192, F4: or "with N wounds remaining", never more than its W).
        m.wounds_remaining = e.wounds != 0 ? std::min(e.wounds, m.characteristics.wounds) : m.characteristics.wounds;
        if (e.wounds_dice) {
            // M204 (D-234, own decision): "with D3 wounds remaining" is rolled with the D6, once it succeeds (one
            // decision of its player's, D-095), never more than its W.
            m.wounds_remaining = std::min(std::max(1, roll_characteristic(dice, *e.wounds_dice).value), m.characteristics.wounds);
        }
        if (const std::optional<Position> at = nearest_spot(state, e.unit, m, e.model.position, true)) {
            m.position = *at;
            u->models.push_back(m);
            std::erase_if(u->destroyed_models, [&m](const Model& x) { return x.id == m.id; });
            ev.set_up = true;
            ev.position = *at;
        }
    }
    events.push_back(std::move(ev));
}

void describe_set_back_up_roll(const GameState& state, RollDiceInfo& info) {
    if (state.flow.set_back_ups.empty()) return;
    const SetBackUpEntry& e = state.flow.set_back_ups.front();
    info.dice = 1;
    info.expression = "D6";
    info.need = e.on;
    info.rule = record_name(state, e.record);
}

// ---- a rule's shooting (Guns Blazing) ----

std::optional<PendingDecision> rule_shoot_decision(const GameState& state) {
    const RuleShooting& r = *state.flow.rule_shooter;
    const Unit* u = state.find_unit(r.unit);
    // Its unit selected to shoot (its rules triggered then come first), or destroyed meanwhile: no decision.
    if (u == nullptr || is_destroyed(*u) || u->phase_flags.selected_to_shoot) return std::nullopt;
    return PendingDecision{u->side, decision::RuleShoot{r.record, r.unit, r.target}};
}

void allow_rule_shooting(GameState& state, RuleShooting shooting) {
    if (state.flow.rule_shooter) {
        state.flow.rule_shooters_next.push_back(std::move(shooting));
    } else {
        state.flow.rule_shooter = std::move(shooting);
    }
}

std::vector<GameAction> legal_for(const GameState& state, const decision::RuleShoot& d) {
    std::vector<GameAction> out{action::DeclineRuleShooting{d.unit}};  // "can": declining first
    const Unit* u = state.find_unit(d.unit);
    if (u == nullptr) return out;
    const RuleShooting* r = state.flow.rule_shooter ? &*state.flow.rule_shooter : nullptr;
    if (r != nullptr && r->snap) {
        // M174b (D-189, ST2): snap shooting (15.09: an unengaged unit), or normal shooting where the rule allows it.
        for (const ShootingType type : {ShootingType::Snap, ShootingType::Normal}) {
            if (type == ShootingType::Normal && !r->normal) continue;
            if (!shooting_type_problem(state, *u, type) && has_shot_option(state, *u, type)) {
                out.push_back(action::Shoot{d.unit, type, {}});
            }
        }
        return out;
    }
    for (const ShootingType type : eligible_shooting_types(state, *u)) {
        if (type == ShootingType::Snap) continue;
        if (r != nullptr && r->normal_only && type != ShootingType::Normal) continue;  // M174b (D-189)
        if (has_shot_option(state, *u, type)) out.push_back(action::Shoot{d.unit, type, {}});
    }
    return out;
}

std::optional<std::string> rule_shot_problem(const GameState& state, const action::Shoot& a) {
    const auto& d = std::get<decision::RuleShoot>(state.pending->kind);
    const std::string name = record_name(state, d.record);
    if (a.unit != d.unit) return "D-175: " + name + "'s unit is " + unit_label(d.unit) + ", not " + unit_label(a.unit);
    const RuleShooting* r = state.flow.rule_shooter ? &*state.flow.rule_shooter : nullptr;
    if (r != nullptr && r->snap) {
        // M174b (D-189, ST2): snap shooting, or normal shooting where the rule allows it.
        if (a.type != ShootingType::Snap && !(a.type == ShootingType::Normal && r->normal)) {
            return "D-189: " + name + "'s unit shoots using snap shooting (15.09)" +
                   std::string(r->normal ? " or normal shooting" : "");
        }
    } else if (a.type == ShootingType::Snap) {
        return "D-175: " + name + "'s unit shoots as if it were its Shooting phase";
    } else if (r != nullptr && r->normal_only && a.type != ShootingType::Normal) {
        return "D-189: " + name + "'s unit shoots using normal shooting";
    }
    for (const ShotDeclaration& s : a.shots) {
        // M204 (D-234, SD1): a shoot on death: only its destroyed models shoot, at the destroyer or any target.
        const bool kept = std::any_of(state.flow.fighting_dead.begin(), state.flow.fighting_dead.end(),
                                      [&d](const FightOnDeathEntry& e) { return e.shoot && e.unit == d.unit; });
        if (kept && r != nullptr && !r->models.empty() &&
            std::find(r->models.begin(), r->models.end(), s.model) == r->models.end()) {
            return "D-234: only the models " + name + " kept in play shoot (not model " + std::to_string(s.model.v) + ")";
        }
        if (s.target != d.target && !(r != nullptr && r->any_target)) {
            return "D-175: " + name + "'s unit must target only " + unit_label(d.target) + " (not " + unit_label(s.target) + ")";
        }
        // M203 (D-233, ST3): only some models, with some weapons ("can shoot with its sentry weapon").
        const Unit* u = state.find_unit(d.unit);
        const Model* m = u != nullptr ? find_model(*u, s.model) : nullptr;
        if (m != nullptr && s.weapon_index < m->weapons.size() &&
            !rule_shooting_allows(state, d.unit, *m, m->weapons[s.weapon_index])) {
            return "D-233: " + name + " lets only some of its unit's models and weapons shoot (not " +
                   m->weapons[s.weapon_index].name + " of model " + std::to_string(s.model.v) + ")";
        }
    }
    return std::nullopt;
}

ValidationResult validate_details(const GameState& state, Side, const action::DeclineRuleShooting& a) {
    const auto* d = std::get_if<decision::RuleShoot>(&state.pending->kind);
    if (d == nullptr || d->unit != a.unit) return ValidationResult::failure("D-175: " + unit_label(a.unit) + " is not shooting by a rule");
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::DeclineRuleShooting& a, DiceSource&, Events& events) {
    const bool kept = state.flow.rule_shooter && !state.flow.rule_shooter->models.empty();
    state.flow.rule_shooter.reset();
    if (kept) remove_fighting_dead(state, a.unit, events);  // M204 (D-234, SD1): the models kept in play are removed
}

// ---- a rule's charge (Merciless Pursuit) ----

void rule_charge(GameState& state, UnitId unit, UnitId target, Events& events) {
    const Unit* u = state.find_unit(unit);
    if (u == nullptr || is_destroyed(*u) || declare_charge_problem(state, *u)) return;
    declare_charge(state, unit, std::nullopt, events);
    if (state.flow.charge && state.flow.charge->unit == unit) {
        state.flow.charge->only_target = target;
        state.flow.charge->no_bonus = true;
    }
}

// ---- Horrors are Pink: a datasheet switched ----

void check_datasheet_switch(GameState& state, UnitId unit, Events& events) {
    if (!records_in_play(state)) return;
    const Unit* u = state.find_unit(unit);
    if (u == nullptr || is_destroyed(*u)) return;
    const std::optional<DatasheetSwitch> sw = record_datasheet_switch(state, *u);
    if (!sw) return;
    const UnitTemplate* t = find_template(state, u->side, sw->datasheet);
    if (t == nullptr) return;
    const Unit sheet = t->unit;
    const std::vector<RecordAttachment> lent = t->attachments;
    const std::string from = u->name;
    Unit& w = *state.find_unit(unit);
    w.name = sheet.name;
    w.faction_keywords = sheet.faction_keywords;
    w.keywords = sheet.keywords;
    w.abilities = sheet.abilities;
    std::vector<ModelId> models;
    for (const Model& m : w.models) models.push_back(m.id);
    const Side side = w.side;
    std::vector<std::uint32_t> dropped;
    edit_rules(state, [&](ArmyRulesState& r) {
        // The old datasheet's rules (its army and datasheet abilities) are no longer the unit's; the new one's are.
        std::erase_if(r.attachments, [&](const RecordAttachment& a) {
            if (a.unit != unit) return false;
            const RuleKind k = r.records.at(a.record).key.kind;
            const bool own = k == RuleKind::DatasheetAbility || k == RuleKind::ArmyRule;
            if (own) dropped.push_back(a.record);
            return own;
        });
        for (RecordAttachment a : lent) {
            const RuleKind k = r.records.at(a.record).key.kind;
            if (k != RuleKind::DatasheetAbility && k != RuleKind::ArmyRule) continue;
            a.unit = unit;
            a.side = side;
            a.models = models;
            r.attachments.push_back(std::move(a));
        }
    });
    rewrite_unit_grants(state, unit, dropped);  // the old datasheet's grants out, the new one's in (D-148)
    events.push_back(event::DatasheetChanged{record_name(state, sw->record), unit, from, sheet.name});
}

// ---- Soul Link: datasheet abilities lent ----

void copy_abilities(GameState& state, std::uint32_t record, Side side, UnitId unit, ModelId bearer, UnitId from,
                    Events& events) {
    const Unit* src = state.find_unit(from);
    if (src == nullptr) return;
    // The selected CHARACTER model: the unit's CHARACTER part's first model (its own unit's first model otherwise).
    std::optional<ModelId> character;
    for (const Model& m : src->models) {
        if (model_has_keyword(*src, m, "Character")) {
            character = m.id;
            break;
        }
    }
    // Own decision (D-175): selecting the bearer itself changes nothing.
    if (!character || (from == unit && *character == bearer)) return;
    AbilitySwap swap{record, side, unit, bearer, {}, {}};
    edit_rules(state, [&](ArmyRulesState& r) {
        const auto is_sheet = [&r](const RecordAttachment& a) {
            return r.records.at(a.record).key.kind == RuleKind::DatasheetAbility;
        };
        const auto holds = [](const RecordAttachment& a, UnitId u, ModelId m) {
            return a.unit == u && (a.models.empty() || std::find(a.models.begin(), a.models.end(), m) != a.models.end());
        };
        // The selected model's abilities, read before the bearer's own are taken out (the same unit's other CHARACTER).
        for (const RecordAttachment& a : r.attachments) {
            if (!is_sheet(a) || !holds(a, from, *character)) continue;
            swap.added.push_back(RecordAttachment{a.record, side, unit, {bearer}});
        }
        for (auto it = r.attachments.begin(); it != r.attachments.end();) {
            if (is_sheet(*it) && holds(*it, unit, bearer)) {
                swap.removed.push_back(*it);
                it = r.attachments.erase(it);
            } else {
                ++it;
            }
        }
        for (const RecordAttachment& a : swap.added) r.attachments.push_back(a);
        r.swaps.push_back(swap);
    });
    std::vector<std::uint32_t> dropped;
    for (const RecordAttachment& a : swap.removed) dropped.push_back(a.record);
    rewrite_unit_grants(state, unit, dropped);  // the bearer's own abilities' grants out, the lent ones' in (D-148)
    events.push_back(event::AbilitiesCopied{record_name(state, record), unit, bearer, character, false});
}

void restore_abilities(GameState& state, std::uint32_t record, std::optional<UnitId> unit, Events* events) {
    if (!state.army_rules) return;
    const auto& swaps = state.army_rules->swaps;
    if (std::none_of(swaps.begin(), swaps.end(), [&](const AbilitySwap& s) { return s.record == record && (!unit || s.unit == *unit); })) {
        return;
    }
    std::vector<AbilitySwap> done;
    edit_rules(state, [&](ArmyRulesState& r) {
        for (auto it = r.swaps.begin(); it != r.swaps.end();) {
            if (it->record != record || (unit && it->unit != *unit)) {
                ++it;
                continue;
            }
            for (const RecordAttachment& a : it->added) {
                const auto at = std::find(r.attachments.begin(), r.attachments.end(), a);
                if (at != r.attachments.end()) r.attachments.erase(at);
            }
            for (const RecordAttachment& a : it->removed) r.attachments.push_back(a);
            done.push_back(*it);
            it = r.swaps.erase(it);
        }
    });
    for (const AbilitySwap& s : done) {
        std::vector<std::uint32_t> dropped;
        for (const RecordAttachment& a : s.added) dropped.push_back(a.record);
        rewrite_unit_grants(state, s.unit, dropped);  // the lent abilities' grants out, the bearer's own back (D-148)
    }
    if (events == nullptr) return;
    for (const AbilitySwap& s : done) {
        events->push_back(event::AbilitiesCopied{record_name(state, s.record), s.unit, s.model, std::nullopt, true});
    }
}

// ---- attacks cancelled or dropped, an arrival denied ----

void cancel_rule_unit_attacks(GameState& state, UnitId unit) {
    if (state.flow.deferred_shooting && state.flow.deferred_shooting->unit == unit) {
        state.flow.deferred_shooting.reset();  // "instead of making any attacks with its ranged weapons"
        end_firing_deck(state);
    }
    if (state.flow.rule_shooter && state.flow.rule_shooter->unit == unit) state.flow.rule_shooter.reset();
    std::erase_if(state.flow.rule_shooters_next, [unit](const RuleShooting& r) { return r.unit == unit; });  // D-234
}

void drop_attacks_at(GameState& state, UnitId attacker, UnitId target, const std::string& rule, Events& events) {
    Unit* a = state.find_unit(attacker);
    if (a == nullptr) return;
    if (std::find(a->phase_flags.cannot_target.begin(), a->phase_flags.cannot_target.end(), target) ==
        a->phase_flags.cannot_target.end()) {
        a->phase_flags.cannot_target.push_back(target);
    }
    if (state.flow.deferred_shooting && state.flow.deferred_shooting->unit == attacker) {
        std::erase_if(state.flow.deferred_shooting->selections, [target](const WeaponSelection& s) { return s.target == target; });
    }
    // Codex review: and its attacks in progress at the target (new targets selected as they go on, 04.03.03): their
    // batches not begun are dropped.
    if (state.flow.attack && state.flow.attack->attacker == attacker) {
        AttackFlow& f = *state.flow.attack;
        for (std::size_t i = 0; i < f.batches.size(); ++i) {
            const bool begun = (f.current && f.current->batch == i) || (f.rolling && f.rolling->batch == i);
            if (!f.batch_done[i] && !begun && f.batches[i].target == target) f.batch_done[i] = true;
        }
    }
    events.push_back(event::AttacksDropped{rule, attacker, target});
}

void deny_arrival(GameState& state, UnitId unit, const std::string& rule, Events& events) {
    std::optional<Unit> u = take_unit(state.units, unit);
    if (!u) return;
    // Back into Strategic Reserves as it was (not a repositioned unit, 20.02: it never arrived), and not this turn.
    u->turn_flags.cannot_arrive = true;
    u->turn_flags.set_up_this_turn = false;
    const Side side = u->side;
    insert_sorted(state.reserves, std::move(*u));
    events.push_back(event::ArrivalDenied{rule, unit, side});
}

}  // namespace wh40k::core::detail
