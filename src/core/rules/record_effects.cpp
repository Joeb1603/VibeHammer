#include "core/rules/record_effects.hpp"

#include <algorithm>
#include <cctype>
#include <span>
#include <string>
#include <tuple>

#include "core/geometry/distance.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/oval.hpp"
#include "core/geometry/units.hpp"
#include "core/geometry/within_range.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/orders.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/stratagem_targets.hpp"
#include "core/rules/terrain.hpp"
#include "core/rules/unit_strength.hpp"
#include "core/state/battlefield_roles.hpp"
#include "core/state/game_state.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

namespace {

const ArmyRulesState* rules_of(const GameState& s) noexcept {
    return s.army_rules && !s.army_rules->attachments.empty() ? &*s.army_rules : nullptr;
}

bool contains(const std::vector<ModelId>& ids, ModelId id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// M148 (D-150): `unit` is one of the units side `side`'s selection `name` holds (the focus of hatred).
// M159 (D-165): with `owner`, only the selection that unit's rule made ("own": "this model's victim").
bool in_selection(const GameState& s, Side side, const std::string& name, UnitId unit,
                  std::optional<UnitId> owner = std::nullopt) {
    return std::any_of(s.rule_effects.begin(), s.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        return x.side == side && x.name == name && (!owner || x.unit == owner) &&
               std::find(x.selected.begin(), x.selected.end(), unit) != x.selected.end();
    });
}

bool same_name(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

// M162 (D-168): app 02.01.01 "each datasheet name acts as an additional keyword for that unit" (a record's HAVOCS,
// WARP TALONS): the unit's datasheet's name, or an attached part's while one of its models is in the unit (19.03).
bool record_keyword(const Unit& unit, std::string_view k) {
    if (has_keyword(unit, k)) return true;
    if (same_name(unit.name, k) && (unit.attached.empty() || unit.models.empty() ||
                                    std::any_of(unit.models.begin(), unit.models.end(), [&unit](const Model& m) {
                                        return attached_part_of(unit, m.id) == nullptr;
                                    }))) {
        return true;
    }
    return std::any_of(unit.attached.begin(), unit.attached.end(), [&](const AttachedUnit& p) {
        return same_name(p.name, k) &&
               (unit.models.empty() || std::any_of(p.models.begin(), p.models.end(), [&unit](ModelId id) {
                    return find_model(unit, id) != nullptr;
                }));
    });
}

bool model_record_keyword(const Unit& unit, const Model& m, std::string_view k) {
    if (model_has_keyword(unit, m, k)) return true;
    const AttachedUnit* part = attached_part_of(unit, m.id);
    return same_name(part != nullptr ? part->name : unit.name, k);
}

}  // namespace

// M168 (D-174): `side`'s WARLORD model (25.02) has one of these keywords (its datasheet's name too, app 02.01.01),
// wherever its unit is.
bool warlord_has_keyword(const GameState& state, Side side, const std::vector<std::string>& keywords) {
    const auto holds = [&](const Unit& u) {
        if (u.side != side) return false;
        return std::any_of(u.models.begin(), u.models.end(), [&](const Model& m) {
            return m.warlord && std::any_of(keywords.begin(), keywords.end(),
                                            [&](const std::string& k) { return model_record_keyword(u, m, k); });
        });
    };
    return std::any_of(state.units.begin(), state.units.end(), holds) ||
           std::any_of(state.reserves.begin(), state.reserves.end(), holds) ||
           std::any_of(state.embarked.begin(), state.embarked.end(), [&](const EmbarkedUnit& e) { return holds(e.unit); });
}

namespace {

// M163 (D-169): "has_ability": the model's own datasheet's ability of that name (19.04).
bool model_has_ability(const Unit& unit, const Model& m, std::string_view name) {
    const std::vector<AbilityText>& own = model_abilities(unit, m);
    return std::any_of(own.begin(), own.end(), [name](const AbilityText& a) { return same_name(a.name, name); });
}

bool keywords_match(const RecordUnitFilter& f, const Unit& unit) {
    // M203 (D-233, CN4): one or more of its models has a W of N or more (its datasheet's: a keyword grant's exclusion).
    if (f.models_wounds_at_least != 0 && std::none_of(unit.models.begin(), unit.models.end(), [&f](const Model& m) {
            return m.characteristics.wounds >= f.models_wounds_at_least;
        })) {
        return false;
    }
    if (!f.has_ability.empty() && std::none_of(unit.models.begin(), unit.models.end(), [&](const Model& m) {
            return model_has_ability(unit, m, f.has_ability);
        })) {
        return false;
    }
    for (const std::string& k : f.keywords) {
        if (!record_keyword(unit, k)) return false;
    }
    for (const std::string& k : f.not_keywords) {
        if (record_keyword(unit, k)) return false;
    }
    // M149 (D-151): one of them at least ("PSYKER/DAEMON").
    if (!f.any_keywords.empty() && std::none_of(f.any_keywords.begin(), f.any_keywords.end(),
                                                [&unit](const std::string& k) { return record_keyword(unit, k); })) {
        return false;
    }
    return true;
}

// ---- M158 (D-164): the unit's state (C1-C8) ----

bool state_holds(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit,
                 const std::vector<ModelId>& own);
// M173 (D-180): the doctrine `name` is active for `unit` (CD4), and `side`'s army includes a unit of `f` (AS3).
bool doctrine_active_for(const GameState& s, const Unit& unit, const std::string& name);
bool army_includes_holds(const GameState& s, Side side, const RecordUnitFilter& f);
bool state_holds_and_matches(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit);
bool unit_matches(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit,
                  const std::vector<ModelId>& own);
bool model_matches(const RecordUnitFilter& f, const Unit& unit, const Model& m);
bool led(const Unit& unit);
bool hidden_unit(const GameState& s, const Unit& unit);
// M174 (D-187): the parts of TR1, TR2, CN3 and OB1 (defined with the readers below).
bool entrenched_now(const GameState& s, const Unit& unit);

// M164 (D-170): the choice its unit (M176, D-192: or its army) made under the name `as` is in force with option `option`
// (1-based).
bool chosen_holds(const GameState& s, const std::string& as, std::uint32_t option, Side side, const Unit& unit) {
    return std::any_of(s.rule_effects.begin(), s.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        // M176 (D-192, F2): an army's choice (no unit: Templar Vows) is in force for every unit. M181b (D-199, F5): or a
        // set of options holding this one ("select up to two ... abilities").
        return x.side == side && x.name == as && (!x.unit || *x.unit == unit.id) && x.option &&
               (*x.option + 1 == option || (option > 0 && option_set_holds(*x.option, option - 1)));
    });
}

// The models a positional part measures from: `own` where given (a "while" condition: the rule's own models), else all.
template <typename F>
bool any_measured_model(const Unit& unit, const std::vector<ModelId>& own, F&& f) {
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&](const Model& m) { return (own.empty() || contains(own, m.id)) && f(m); });
}

// M168 (D-174): the unit's choice named `as` chose an objective marker (an option after its named ones) and a measured
// model is within range of it (14.02).
bool chosen_objective_holds(const GameState& s, const std::string& as, Side side, const Unit& unit,
                            const std::vector<ModelId>& own) {
    if (!s.mission || !s.army_rules) return false;
    for (const ActiveRuleEffect& x : s.rule_effects) {
        // M176 (D-192, F2): an army's choice (no unit: Vowed Target) is read for every unit.
        if (x.side != side || x.name != as || (x.unit && *x.unit != unit.id) || !x.option) continue;
        if (x.record >= s.army_rules->records.size()) continue;
        const RuleRecord& r = s.army_rules->records[x.record];
        if (x.effect >= r.effects.size()) continue;
        for (const RecordStep& st : r.effects[x.effect].steps) {
            const auto* c = std::get_if<RecordChoose>(&st);
            if (c == nullptr || !c->objectives || *x.option < c->options) continue;
            const std::size_t index = *x.option - c->options;
            if (index >= s.mission->objectives.size()) continue;
            const ObjectiveArea& area = s.mission->objectives[index];
            if (any_measured_model(unit, own, [&area](const Model& m) { return model_within_objective(m, area); })) {
                return true;
            }
        }
    }
    return false;
}

// M174 (D-187, TR1): one or more of the measured models within a terrain area (D-009, 13.01).
bool within_terrain_area(const GameState& s, const Unit& unit, const std::vector<ModelId>& own) {
    return any_measured_model(unit, own, [&s](const Model& m) {
        return std::any_of(s.terrain.begin(), s.terrain.end(),
                           [&m](const TerrainArea& a) { return model_within_area(pose_of(m), a); });
    });
}

// M174 (D-187, CN3): one or more of the measured models equipped with a weapon that has one of `kinds` of its own
// ("equipped with one or more Torrent/Melta weapons").
bool equipped_with_any(const Unit& unit, const std::vector<WeaponAbility>& kinds, const std::vector<ModelId>& own) {
    return any_measured_model(unit, own, [&kinds](const Model& m) {
        return std::any_of(m.weapons.begin(), m.weapons.end(), [&kinds](const Weapon& w) {
            return std::any_of(w.profiles.begin(), w.profiles.end(), [&kinds](const WeaponProfile& p) {
                return std::any_of(p.abilities.begin(), p.abilities.end(), [&kinds](const WeaponAbility& a) {
                    return std::any_of(kinds.begin(), kinds.end(),
                                       [&a](const WeaponAbility& k) { return k.index() == a.index(); });
                });
            });
        });
    });
}

// M174 (D-187, OB1): the objectives (by index) `side`'s entries put in state `name`.
bool objective_in_state(const GameState& s, Side side, const std::string& name, std::uint32_t objective) {
    return std::any_of(s.rule_effects.begin(), s.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        return x.side == side && x.objective == std::optional<std::uint32_t>(objective) && x.name == name;
    });
}

// M174 (D-187, OB1): a measured model within range (14.02) of an objective in state `name` for `side`.
bool in_objective_state(const GameState& s, Side side, const std::string& name, const Unit& unit,
                        const std::vector<ModelId>& own) {
    if (!s.mission) return false;
    for (std::uint32_t i = 0; i < s.mission->objectives.size(); ++i) {
        if (!objective_in_state(s, side, name, i)) continue;
        const ObjectiveArea& area = s.mission->objectives[i];
        if (any_measured_model(unit, own, [&area](const Model& m) { return model_within_objective(m, area); })) return true;
    }
    return false;
}

bool events_hold(const GameState& s, const Unit& unit, const std::vector<RecordEvent>& events) {
    const UnitTurnFlags& t = unit.turn_flags;
    for (const RecordEvent e : events) {
        bool did = false;
        switch (e) {
            case RecordEvent::Charged: did = t.made_charge_move; break;  // 11.04
            case RecordEvent::Advanced: did = t.advanced; break;
            case RecordEvent::FellBack: did = t.fell_back; break;
            case RecordEvent::Disembarked: did = t.disembarked; break;  // 18.04 (FAQ Q18)
            // App 20.03.01: set up as Reinforcements (an ingress move); a disembark set-up is not (own decision).
            case RecordEvent::Arrived: did = t.set_up_this_turn && !t.disembarked; break;
            case RecordEvent::DeepStrike: did = t.deep_struck; break;  // 24.09
            case RecordEvent::Targeted: did = unit.phase_flags.targeted; break;
            case RecordEvent::DestroyedUnit: did = unit.phase_flags.destroyed_unit; break;  // M164 (D-170)
            // M174 (D-187, TR2 and CN2): set up this turn (20.03, 18.02, a rule's set-up), a model moved more than 3"
            // this turn (read as 24.16 [HEAVY] reads it), a Normal move (09.05), Remain Stationary (09.04) and a model
            // destroyed this phase.
            case RecordEvent::SetUp: did = t.set_up_this_turn; break;
            case RecordEvent::MovedOver3: did = t.moved_over_3in; break;
            case RecordEvent::NormalMove: did = t.made_normal_move; break;
            case RecordEvent::RemainedStationary: did = t.remained_stationary; break;
            case RecordEvent::DestroyedModel: did = unit.phase_flags.destroyed_model; break;
            // M177 (D-193, F1): "if this unit was eligible to fight this phase" (12.08 Eligible If). The flag is cleared
            // only as the next Fight or Movement phase starts, so it is read in the Fight phase alone.
            case RecordEvent::EligibleToFight:
                did = unit.phase_flags.eligible_to_fight_this_phase && phase_of(s.flow.stage) == Phase::Fight;
                break;
            case RecordEvent::WasCharged: did = t.was_charged; break;  // M203 (D-233, CN4)
            case RecordEvent::SetUpThisPhase: did = unit.phase_flags.set_up; break;  // M207 (D-237)
            case RecordEvent::NormalMoveThisPhase: did = unit.phase_flags.made_normal_move; break;
        }
        if (!did) return false;
    }
    return true;
}

// 14.02: the unit's range of the mission's objectives, with their control by `side`.
bool objective_holds(const GameState& s, RecordObjectiveRange range, Side side, const Unit& unit,
                     const std::vector<ModelId>& own) {
    bool any = false;
    bool controlled = false;
    bool not_controlled = false;
    if (s.mission) {
        for (const ObjectiveArea& area : s.mission->objectives) {
            if (!any_measured_model(unit, own, [&area](const Model& m) { return model_within_objective(m, area); })) continue;
            any = true;
            (area.controller == side ? controlled : not_controlled) = true;
        }
    }
    switch (range) {
        case RecordObjectiveRange::Any: return any;
        case RecordObjectiveRange::Controlled: return controlled;
        case RecordObjectiveRange::NotControlled: return not_controlled;
        case RecordObjectiveRange::None: return !any;
    }
    return false;
}

// D-164 (own decision): a base is wholly within `mm` of a zone when it is wholly within the zone, or its gap to the zone
// plus its own largest dimension is within `mm` (the far side of the base is no further than that).
bool base_wholly_within_of(const RegionRef& zone, const Model& m, float mm) {
    const BasePose p = pose_of(m);
    if (pose_wholly_within(zone, p)) return true;
    const float largest = std::max(m.base.diameter_mm, m.base.length_mm);  // whatever its facing
    return within(pose_distance(zone, p) + largest, mm);
}

// M203 (D-233, CN4): "while the bearer's unit is wholly within 3\" of one or more friendly TRANSPORT models" (D-009:
// every model of the unit wholly within that distance of one of them, of any of `near`).
bool near_wholly(const Unit& unit, const std::vector<const Unit*>& near, float range) {
    return !unit.models.empty() && std::all_of(unit.models.begin(), unit.models.end(), [&](const Model& m) {
        return std::any_of(near.begin(), near.end(), [&](const Unit* v) {
            return std::any_of(v->models.begin(), v->models.end(),
                               [&](const Model& n) { return wholly_within_of(pose_of(m), pose_of(n), range); });
        });
    });
}

bool near_holds(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit,
                const std::vector<ModelId>& own) {
    const float range = inches_to_mm(static_cast<float>(f.near_in));
    const std::vector<UnitId> engaged = f.near_engaged ? engaged_enemy_units(s, unit) : std::vector<UnitId>{};
    // M174 (D-187, CN3): "with a T greater than or equal to this unit's T" (19.02: each unit's T), read last, for the
    // units near it only (Codex on PR 141).
    const auto tough_enough = [&](const Unit& v) {
        return !f.near_toughness_at_least || target_toughness(s, v) >= target_toughness(s, unit);
    };
    const auto candidate = [&](const Unit& v) {
        if (v.id == unit.id || is_destroyed(v) || !state_holds_and_matches(s, f.near.front(), side, v)) return false;
        // 03.04: engaged, measured from the rule's own models too (D-164 section 3).
        return !f.near_engaged || std::find(engaged.begin(), engaged.end(), v.id) != engaged.end();
    };
    if (f.near_wholly) {
        // M203 (D-233, CN4; Codex on PR 204): every model wholly within range of a model of one or more of those units,
        // not necessarily the same one for every model.
        std::vector<const Unit*> near_units;
        for (const Unit& v : s.units) {
            if (candidate(v) && tough_enough(v)) near_units.push_back(&v);
        }
        return near_wholly(unit, near_units, range) != f.near_none;
    }
    const bool near = std::any_of(s.units.begin(), s.units.end(), [&](const Unit& v) {
        if (!candidate(v)) return false;
        const float reach = f.near_engaged ? kEngagementRangeMm : range;
        const bool close = any_measured_model(unit, own, [&](const Model& m) {
            const std::optional<float> d = model_distance_to_unit(pose_of(m), v);
            return d && within(*d, reach);
        });
        return close && tough_enough(v);
    });
    return near != f.near_none;
}

// M210 (D-240, LA4): "if it has not shot with its Deathstrike missile this battle": a model of the unit has that weapon,
// not shot (24.26) nor selected in the shooting about to start (own decision: a player who declared it has chosen to shoot
// it, so the marker's rule isn't offered for that shooting).
bool one_shot_left(const GameState& s, const Unit& unit, std::string_view weapon) {
    const auto selected = [&](const Model& m, std::size_t w) {
        const std::optional<DeferredShooting>& d = s.flow.deferred_shooting;
        return d && d->unit == unit.id && std::any_of(d->selections.begin(), d->selections.end(), [&](const WeaponSelection& x) {
            return x.attacker == m.id && x.weapon_index == w;
        });
    };
    for (const Model& m : unit.models) {
        for (std::size_t w = 0; w < m.weapons.size(); ++w) {
            if (same_name(m.weapons[w].name, weapon) && !m.weapons[w].one_shot_spent && !selected(m, w)) return true;
        }
    }
    return false;
}

bool makeup_holds(const RecordUnitFilter& f, const Unit& unit, const std::vector<ModelId>& own) {
    for (const std::string& type : f.has_models) {
        // M209 (D-239, F5): "count" of them (one by default).
        const auto n = std::count_if(unit.models.begin(), unit.models.end(),
                                     [&type](const Model& m) { return m.type_name == type; });
        if (n < f.has_models_count) return false;
    }
    if (f.at_least_models != 0 && static_cast<int>(unit.models.size()) < f.at_least_models) return false;
    if (!f.every_other.empty()) {
        for (const Model& m : unit.models) {
            if (contains(own, m.id)) continue;
            if (std::find(f.except_models.begin(), f.except_models.end(), m.type_name) != f.except_models.end()) continue;
            if (!model_matches(f.every_other.front(), unit, m)) return false;
        }
    }
    return true;
}

// M203 (D-233, CN4): every model wholly within N" of one or more battlefield edges (each its own edge; D-009: the far
// side of its base within that distance).
bool wholly_near_edge(const GameState& s, const Unit& unit, float mm) {
    return !unit.models.empty() && std::all_of(unit.models.begin(), unit.models.end(), [&](const Model& m) {
        const BasePose p = pose_of(m);
        const BaseExtents ex = base_extents(p.base, p.facing_deg);
        for (const BattlefieldEdge e : {BattlefieldEdge::North, BattlefieldEdge::South, BattlefieldEdge::East,
                                        BattlefieldEdge::West}) {
            const float across = e == BattlefieldEdge::North || e == BattlefieldEdge::South ? 2.0f * ex.half_y_mm
                                                                                          : 2.0f * ex.half_x_mm;
            if (within(edge_gap(s, p, e) + across, mm)) return true;
        }
        return false;
    });
}

// M203 (D-233, CN4): the edge's "wholly_within_in", the WARLORD's keywords (every one), the core stratagems the unit was
// targeted with this phase (UnitPhaseFlags::stratagems, recorded for a record that reads them).
bool m203_state_holds(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit) {
    if (f.edge_wholly_in != 0 && !wholly_near_edge(s, unit, inches_to_mm(static_cast<float>(f.edge_wholly_in)))) {
        return false;
    }
    if (!f.warlord.empty()) {
        const auto holds = [&](const Unit& u) {
            return u.side == side && std::any_of(u.models.begin(), u.models.end(), [&](const Model& m) {
                       return m.warlord && std::all_of(f.warlord.begin(), f.warlord.end(),
                                                       [&](const std::string& k) { return model_record_keyword(u, m, k); });
                   });
        };
        const bool any = std::any_of(s.units.begin(), s.units.end(), holds) ||
                         std::any_of(s.reserves.begin(), s.reserves.end(), holds) ||
                         std::any_of(s.embarked.begin(), s.embarked.end(), [&](const EmbarkedUnit& e) { return holds(e.unit); });
        if (!any) return false;
    }
    const auto targeted_with = [&unit](const std::string& n) {
        return std::find(unit.phase_flags.stratagems.begin(), unit.phase_flags.stratagems.end(), n) !=
               unit.phase_flags.stratagems.end();
    };
    if (!f.stratagems_this_phase.empty() &&
        std::none_of(f.stratagems_this_phase.begin(), f.stratagems_this_phase.end(), targeted_with)) {
        return false;
    }
    return std::none_of(f.not_stratagems_this_phase.begin(), f.not_stratagems_this_phase.end(), targeted_with);
}

// `own`: the rule's own models (a "while" condition's: positional parts measure from them; "every_other" skips them).
bool state_holds(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit,
                 const std::vector<ModelId>& own) {
    if (!f.reads_state()) return true;
    switch (f.strength) {  // Rules Appendix: Starting Strength, Half-strength
        case RecordStrength::Any: break;
        case RecordStrength::Starting:
            if (below_starting_strength(unit)) return false;
            break;
        case RecordStrength::BelowStarting:
            if (!below_starting_strength(unit)) return false;
            break;
        case RecordStrength::BelowHalf:
            if (!below_half_strength(unit)) return false;
            break;
        case RecordStrength::AtOrBelowHalf:
            if (!at_or_below_half_strength(unit)) return false;
            break;
        case RecordStrength::BelowStartingOrWounded:  // M168b (D-175)
            if (!below_starting_strength(unit) &&
                !(unit.starting_strength == 1 && std::any_of(unit.models.begin(), unit.models.end(), [](const Model& m) {
                      return m.wounds_remaining < m.characteristics.wounds;
                  }))) {
                return false;
            }
            break;
    }
    if (f.battle_shocked && unit.battle_shocked != *f.battle_shocked) return false;  // 01.07
    if (f.attached && is_attached(unit) != *f.attached) return false;  // M168b (D-175): "excluding Attached units"
    if (!f.near_marker.empty()) {
        // M168b (D-175): wholly within X" of one or more of its side's markers of that name.
        const float mm = inches_to_mm(static_cast<float>(f.near_marker_in));
        const bool near = !unit.models.empty() && std::any_of(s.markers.begin(), s.markers.end(), [&](const RuleMarker& mk) {
            if (mk.side != side || mk.name != f.near_marker) return false;
            const BasePose pose{mk.position, Base{BaseShape::Round, mk.diameter_mm, 0.0f}, 0.0f};
            return std::all_of(unit.models.begin(), unit.models.end(),
                               [&](const Model& m) { return wholly_within_of(pose_of(m), pose, mm); });
        });
        if (!near) return false;
    }
    if (!events_hold(s, unit, f.this_turn) || !events_hold(s, unit, f.this_phase)) return false;
    if (f.objective && !objective_holds(s, *f.objective, side, unit, own)) return false;
    if (f.opponent_zone_in != 0) {
        const RegionRef zone = zone_of(s, opponent(side));
        const float mm = inches_to_mm(static_cast<float>(f.opponent_zone_in));
        bool any = false;
        for (const Model& m : unit.models) {
            if (!own.empty() && !contains(own, m.id)) continue;
            if (!base_wholly_within_of(zone, m, mm)) return false;
            any = true;
        }
        if (!any) return false;
    }
    if (f.edge_in != 0) {
        const float mm = inches_to_mm(static_cast<float>(f.edge_in));
        const bool near_edge = any_measured_model(unit, own, [&](const Model& m) {
            for (const BattlefieldEdge e : {BattlefieldEdge::North, BattlefieldEdge::South, BattlefieldEdge::East,
                                            BattlefieldEdge::West}) {
                if (within(edge_gap(s, pose_of(m), e), mm)) return true;
            }
            return false;
        });
        if (!near_edge) return false;
    }
    if (!f.near.empty() && !near_holds(s, f, side, unit, own)) return false;
    // M174 (D-187): TR1, HD1, TR2, CN3 and OB1.
    if (f.terrain_area && within_terrain_area(s, unit, own) != *f.terrain_area) return false;
    if (f.hidden && hidden_unit(s, unit) != *f.hidden) return false;
    if (f.entrenched && entrenched_now(s, unit) != *f.entrenched) return false;
    if (!f.equipped_with.empty() && !equipped_with_any(unit, f.equipped_with, own)) return false;
    if (!f.objective_state.empty() && !in_objective_state(s, side, f.objective_state, unit, own)) return false;
    if (!f.carrying.empty()) {
        // M174b (D-189, TP2): "that has an ADEPTUS ASTARTES BATTLELINE unit embarked within it" (Storm and Secure).
        const bool carries = std::any_of(s.embarked.begin(), s.embarked.end(), [&](const EmbarkedUnit& e) {
            return e.transport == unit.id && !e.unit.models.empty() &&
                   record_unit_matches(s, f.carrying.front(), side, e.unit);
        });
        if (!carries) return false;
    }
    if (f.embark_within_in != 0) {
        // M174b (D-189, TP1): "is wholly within 6\" of a friendly TRANSPORT unit, and is eligible to embark within that
        // TRANSPORT unit" (Duty Is Never Done).
        const bool can = std::any_of(s.units.begin(), s.units.end(), [&](const Unit& t) {
            return t.side == unit.side && t.transport && t.id != unit.id && !is_destroyed(t) &&
                   !rule_embark_problem(s, unit.id, t.id, f.embark_within_in);
        });
        if (!can) return false;
    }
    if (f.led && !led(unit)) return false;  // M164 (D-170): 19.04
    if (!f.doctrine.empty() && !doctrine_active_for(s, unit, f.doctrine)) return false;  // M173 (D-180, CD4)
    // M202 (D-232, OR1): affected by that Order, or by any Order.
    if (!f.order.empty() && !affected_by_order(s, unit, &f.order)) return false;
    if (f.order_any && !affected_by_order(s, unit, nullptr)) return false;
    if (!f.one_shot_left.empty() && !one_shot_left(s, unit, f.one_shot_left)) return false;  // M210 (D-240, LA4)
    if (!f.army_includes.empty() && !army_includes_holds(s, side, f.army_includes.front())) return false;  // AS3
    if (!f.chosen_as.empty() && !chosen_holds(s, f.chosen_as, f.chosen_option, side, unit)) return false;
    if (!f.objective_chosen.empty() && !chosen_objective_holds(s, f.objective_chosen, side, unit, own)) return false;
    if (!f.in_aura.empty() && !in_rule_aura(s, side, f.in_aura, unit, f.in_aura_not_from)) return false;  // "within Synapse Range"
    if (!makeup_holds(f, unit, own)) return false;
    // M162 (D-168): "if this unit made a Dark Pact this phase" ("and passed its test": `used_passed` true; "and failed
    // it": false, used and not passed).
    if (!f.used.empty()) {
        const auto has = [&f](const std::vector<std::string>& v) { return std::find(v.begin(), v.end(), f.used) != v.end(); };
        if (!has(unit.phase_flags.rules_used)) return false;
        if (f.used_passed && has(unit.phase_flags.rules_passed) != *f.used_passed) return false;
    }
    // Each branch measures from the same models as the filter (D-164 section 3: the rule's own models).
    if (!f.any_of.empty() && std::none_of(f.any_of.begin(), f.any_of.end(), [&](const RecordUnitFilter& x) {
            return unit_matches(s, x, side, unit, own);
        })) {
        return false;
    }
    // M163 (D-169): none of "none_of", every one of "all_of".
    if (std::any_of(f.none_of.begin(), f.none_of.end(),
                    [&](const RecordUnitFilter& x) { return unit_matches(s, x, side, unit, own); })) {
        return false;
    }
    if (!std::all_of(f.all_of.begin(), f.all_of.end(),
                     [&](const RecordUnitFilter& x) { return unit_matches(s, x, side, unit, own); })) {
        return false;
    }
    // M163 (D-169): visible to a model of another unit of the filter (13.07); a unit that contains one is (own decision:
    // Huron Blackheart's own unit).
    if (!f.visible_to.empty()) {
        const bool seen = std::any_of(s.units.begin(), s.units.end(), [&](const Unit& v) {
            if (is_destroyed(v) || !state_holds_and_matches(s, f.visible_to.front(), side, v)) return false;
            if (v.id == unit.id) return true;
            return std::any_of(v.models.begin(), v.models.end(), [&](const Model& m) {
                return model_matches(f.visible_to.front(), v, m) && unit_visible_to_model(s, m, unit);
            });
        });
        if (!seen) return false;
    }
    return m203_state_holds(s, f, side, unit);  // M203 (D-233)
}

// D-184: conditional grants already read during one query (an aura's reach), by unit: grant_holds_now reads a grant's
// record, effect and sources with the unit (never the model), so the same grant on another model, or read again for
// another source model of the same unit, has the same answer. Keyed by the unit object, not its id: a query's unit may
// be a copy that differs from the state's unit of the same id. Scratch for one call on one const state only.
struct GrantMemo {
    struct Entry {
        const Unit* unit = nullptr;
        const GrantedRule* grant = nullptr;
        bool holds = false;
    };
    std::vector<Entry> entries;
    static bool same(const GrantedRule& a, const GrantedRule& b) {
        return a.record == b.record && a.effect == b.effect && a.sources == b.sources;
    }
    // grant_holds_now(s, unit, g), read once per unit and grant.
    bool holds(const GameState& s, const Unit& unit, const GrantedRule& g) {
        for (const Entry& e : entries) {
            if (e.unit == &unit && same(*e.grant, g)) return e.holds;
        }
        const bool h = grant_holds_now(s, unit, g);
        entries.push_back(Entry{&unit, &g, h});
        return h;
    }
};

// M168 (D-174): the keyword `k` a conditional grant gives a model of `unit` (`model` alone when given) now (Neurocytes:
// SYNAPSE while within Synapse Range), read by the filters that take the state. D-184: each grant read once (`memo`,
// a local one when none is given).
bool conditional_keyword(const GameState& s, const Unit& unit, const Model* model, std::string_view k,
                         GrantMemo* memo = nullptr) {
    GrantMemo local;
    GrantMemo& read = memo != nullptr ? *memo : local;
    for (const Model& m : unit.models) {
        if (model != nullptr && m.id != model->id) continue;
        for (const GrantedRule& g : m.granted) {
            if (!g.effect || g.keyword.empty() || !same_name(g.keyword, k)) continue;
            if (read.holds(s, unit, g)) return true;
        }
    }
    return false;
}

bool has_conditional_keyword(const Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(), [](const Model& m) {
        return std::any_of(m.granted.begin(), m.granted.end(),
                           [](const GrantedRule& g) { return g.effect && !g.keyword.empty(); });
    });
}

// The filter's keywords with the conditional ones read now (only for a unit that has one).
bool keywords_match_now(const GameState& s, const RecordUnitFilter& f, const Unit& unit, const Model* model,
                        GrantMemo* memo = nullptr) {
    const auto has = [&](const std::string& k) {
        return (model != nullptr ? model_record_keyword(unit, *model, k) : record_keyword(unit, k)) ||
               conditional_keyword(s, unit, model, k, memo);
    };
    for (const std::string& k : f.keywords) {
        if (!has(k)) return false;
    }
    for (const std::string& k : f.not_keywords) {
        if (has(k)) return false;
    }
    return f.any_keywords.empty() || std::any_of(f.any_keywords.begin(), f.any_keywords.end(), has);
}

bool unit_matches(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit,
                  const std::vector<ModelId>& own) {
    if (f.own) return false;  // M159 (D-165): read only with its owner (record_unit_matches)
    if (f.friendly && (unit.side == side) != *f.friendly) return false;
    if (!f.selected.empty() && !in_selection(s, side, f.selected, unit.id)) return false;
    if (!keywords_match(f, unit)) {
        // M168 (D-174): or with a conditional keyword (the filter's other parts as before).
        if (!has_conditional_keyword(unit) || !keywords_match_now(s, f, unit, nullptr)) return false;
        RecordUnitFilter rest = f;
        rest.keywords.clear();
        rest.not_keywords.clear();
        rest.any_keywords.clear();
        if (!keywords_match(rest, unit)) return false;
    }
    return state_holds(s, f, side, unit, own);
}

bool unit_matches(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit) {
    return unit_matches(s, f, side, unit, {});
}

bool state_holds_and_matches(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit) {
    return unit_matches(s, f, side, unit, {});
}

// M158 (D-164): a model filter with the unit's state (an aura's "from", an attacker, an effect's "models"); its
// "any_of" branches are model filters too (each its model's own keywords and type, 19.03).
bool model_holds(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit, const Model& m,
                 GrantMemo* memo) {
    if (!model_matches(f, unit, m)) {
        // M168 (D-174): or with a conditional keyword of this model's (Neurocytes' SYNAPSE: a source of Synapse).
        if (!has_conditional_keyword(unit)) return false;
        RecordUnitFilter rest = f;
        rest.keywords.clear();
        rest.not_keywords.clear();
        rest.any_keywords.clear();
        rest.any_of.clear();  // M207 (D-237): its branches are read below, each with the conditional keywords too
        if (!model_matches(rest, unit, m) || !keywords_match_now(s, f, unit, &m, memo)) return false;
    }
    if (f.any_of.empty()) return state_holds(s, f, side, unit, {});
    RecordUnitFilter rest = f;
    rest.any_of.clear();
    return state_holds(s, rest, side, unit, {}) &&
           std::any_of(f.any_of.begin(), f.any_of.end(),
                       [&](const RecordUnitFilter& x) { return model_holds(s, x, side, unit, m, memo); });
}

bool model_holds(const GameState& s, const RecordUnitFilter& f, Side side, const Unit& unit, const Model& m) {
    return model_holds(s, f, side, unit, m, nullptr);
}

bool model_matches(const RecordUnitFilter& f, const Unit& unit, const Model& m) {
    // M158 (D-164): the model's type, and whether it is a bodyguard model (19.02).
    if (!f.types.empty() && std::find(f.types.begin(), f.types.end(), m.type_name) == f.types.end()) return false;
    if (f.bodyguard && !is_bodyguard_model(unit, m.id)) return false;
    if (f.armed_at_least > 0) {  // M164 (D-170): equipped with N or more of those weapons
        const auto n = std::count_if(m.weapons.begin(), m.weapons.end(), [&f](const Weapon& w) {
            return std::find(f.armed_with.begin(), f.armed_with.end(), w.name) != f.armed_with.end();
        });
        if (n < f.armed_at_least) return false;
    }
    if (!f.has_ability.empty() && !model_has_ability(unit, m, f.has_ability)) return false;  // M163 (D-169)
    // M207 (D-237): one of its "any_of" branches, each a model filter ("OFFICER models": the keyword, or the model types
    // whose keyword the datasheet doesn't list).
    if (!f.any_of.empty() && std::none_of(f.any_of.begin(), f.any_of.end(), [&](const RecordUnitFilter& x) {
            return !static_filter(x) || model_matches(x, unit, m);
        })) {
        return false;
    }
    for (const std::string& k : f.keywords) {
        if (!model_record_keyword(unit, m, k)) return false;
    }
    for (const std::string& k : f.not_keywords) {
        if (model_record_keyword(unit, m, k)) return false;
    }
    if (!f.any_keywords.empty() && std::none_of(f.any_keywords.begin(), f.any_keywords.end(),
                                                [&](const std::string& k) { return model_record_keyword(unit, m, k); })) {
        return false;
    }
    return true;
}

// M158 (D-164): 22.03: a Psychic Attack is one made with a weapon with [PSYCHIC] (the profile's own).
bool psychic_weapon(const WeaponProfile& profile) {
    return std::any_of(profile.abilities.begin(), profile.abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<ability::Psychic>(a); });
}

// M158 (D-164, own decision, D-010): the target is the closest eligible target: no other enemy unit visible to the
// attacking model is closer to it than the target (ties are all the closest).
bool closest_target(const GameState& s, const Unit& target, const Unit& attacker, const Model& model) {
    const std::optional<float> d = model_distance_to_unit(pose_of(model), target);
    if (!d) return false;
    return std::none_of(s.units.begin(), s.units.end(), [&](const Unit& v) {
        if (v.side == attacker.side || v.id == target.id || is_destroyed(v)) return false;
        const std::optional<float> dv = model_distance_to_unit(pose_of(model), v);
        return dv && more_than(*d, *dv) && unit_visible_to_model(s, model, v);
    });
}

// M158 (D-164, own decision): a hidden unit is one every model of which is hidden (13.09).
bool hidden_unit(const GameState& s, const Unit& unit) {
    return !unit.models.empty() && std::all_of(unit.models.begin(), unit.models.end(),
                                               [&](const Model& m) { return is_hidden(s, unit, m); });
}

// `side`: the record's (whose selections a "selected" target is read from); `attacker`/`model`: the attacking model.
// M149 (D-151): the profile has a weapon ability of that kind ("attacks": {"ability": ...}: [TORRENT] weapons).
bool has_ability_of_kind(const WeaponProfile& profile, const WeaponAbility& kind) {
    return std::any_of(profile.abilities.begin(), profile.abilities.end(),
                       [&](const WeaponAbility& a) { return a.index() == kind.index(); });
}

bool iequals_ascii(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// M161 (D-167): the profile is of a weapon of these names (its name, or the part before " - ": "Bolt of Change -
// witchfire" is the Bolt of Change), and has none of these abilities of its own.
bool weapon_of(const RecordAttackFilter& f, const WeaponProfile& profile) {
    const std::string_view name = profile.name;
    const std::size_t dash = name.find(" - ");
    const std::string_view stem = dash == std::string_view::npos ? name : name.substr(0, dash);
    const auto named = [&](const std::string& w) { return iequals_ascii(w, name) || iequals_ascii(w, stem); };
    if (!f.weapons.empty() && std::none_of(f.weapons.begin(), f.weapons.end(), named)) return false;
    // M174b (D-189, WA2): "Other melee weapons" (none of these names), and the weapons with one of these abilities of
    // their own ("[Melta]/[Torrent] attacks"; one ability: "Torrent weapons", every reader).
    if (std::any_of(f.not_weapons.begin(), f.not_weapons.end(), named)) return false;
    if (f.ability && !has_ability_of_kind(profile, *f.ability)) return false;
    if (!f.any_ability.empty() && std::none_of(f.any_ability.begin(), f.any_ability.end(), [&profile](const WeaponAbility& a) {
            return has_ability_of_kind(profile, a);
        })) {
        return false;
    }
    return std::none_of(f.without.begin(), f.without.end(),
                        [&profile](const WeaponAbility& a) { return has_ability_of_kind(profile, a); });
}

// M174 (D-187, CN1): the attack's S and the target's T, both as modified (05.02), once the S is known.
struct StrengthAndToughness {
    int s = 0;
    int t = 0;
};

// M158 (D-164): the filter compares the attack's S with the target's T. M174 (D-187): greater, less or at most.
bool reads_s_vs_t(const RecordAttackFilter& f) { return f.s_greater_than_t || f.s_less_than_t || f.s_at_most_t; }

bool s_vs_t_holds(const RecordAttackFilter& f, const StrengthAndToughness* st) {
    if (!reads_s_vs_t(f)) return true;
    if (st == nullptr) return false;
    if (f.s_greater_than_t) return st->s > st->t;
    if (f.s_less_than_t) return st->s < st->t;
    return st->s <= st->t;
}

// M203 (D-233, AT3): the filter's half range and cover (read from `facts`: none, no match) and the attack's fixed D.
bool m203_attack_holds(const RecordAttackFilter& f, const WeaponProfile& profile, const AttackFacts* facts) {
    if ((f.half_range || f.cover) && facts == nullptr) return false;
    if (f.half_range && !facts->half_range) return false;
    if (f.cover && *f.cover != facts->cover) return false;
    if (f.damage_at_most != 0 || f.damage_equal != 0) {
        if (!profile.damage.is_fixed()) return false;  // a random D never matches (own decision)
        const int d = profile.damage.fixed_value();
        if ((f.damage_at_most != 0 && d > f.damage_at_most) || (f.damage_equal != 0 && d != f.damage_equal)) return false;
    }
    return true;
}

// M158 (D-164): `st`: the attack's S and the target's T (only a filter that compares them reads it; null: not known).
bool attack_matches(const GameState& s, const RecordAttackFilter& f, const WeaponProfile& profile, const Unit& target,
                    Side side, const Unit& attacker, const Model& model, const StrengthAndToughness* st = nullptr,
                    const AttackFacts* facts = nullptr) {
    if (f.type && *f.type != profile.kind) return false;
    if (!m203_attack_holds(f, profile, facts)) return false;  // M203 (D-233, AT3)
    if (f.ability && !has_ability_of_kind(profile, *f.ability)) return false;  // M158 (D-164): the weapons with it
    if (!weapon_of(f, profile)) return false;                                   // M161 (D-167)
    if (f.fell_back && !attacker.turn_flags.fell_back) return false;  // M150 (D-152): "if the unit Fell Back this turn"
    if (f.attacker && !model_holds(s, *f.attacker, side, attacker, model)) return false;  // M148 (D-150)
    if (f.psychic && !psychic_weapon(profile)) return false;                               // M158 (D-164)
    if (!s_vs_t_holds(f, st)) return false;
    // M209 (D-239, F6): "own": "transport": the attacking unit disembarked this turn, and that TRANSPORT's selection.
    if (f.target.own_transport) {
        const std::optional<UnitId>& from = attacker.turn_flags.disembarked_from;
        if (!from || !in_selection(s, side, f.target.selected, target.id, *from)) return false;
    }
    // M159 (D-165): "its victim": the attacking unit's own selection ("own").
    if (!f.target.selected.empty() && !f.target.own_transport &&
        !in_selection(s, side, f.target.selected, target.id,
                      f.target.own ? std::optional<UnitId>(attacker.id) : std::nullopt)) {
        return false;
    }
    if (!keywords_match(f.target, target) || !state_holds(s, f.target, side, target, {})) return false;
    if (f.closest && !closest_target(s, target, attacker, model)) return false;
    if (f.hidden && !hidden_unit(s, target)) return false;
    if (f.target_within_in != 0) {
        // M175 (D-191, F7): "an enemy unit within 9\" of this unit" (D-009: a model of each within that distance).
        const float range = inches_to_mm(static_cast<float>(f.target_within_in));
        const bool near = std::any_of(attacker.models.begin(), attacker.models.end(), [&](const Model& a) {
            return std::any_of(target.models.begin(), target.models.end(),
                               [&](const Model& t) { return bases_within(pose_of(a), pose_of(t), range); });
        });
        if (!near) return false;
    }
    // M178 (D-195, F7): the target visible to the attacking model (10.01).
    if (f.target_visible && !unit_visible_to_model(s, model, target)) return false;
    // M147 (D-149): the target within range of an objective (14.02), or of none.
    return !f.target_within_objective || unit_within_range_of_objective(s, target) == *f.target_within_objective;
}

// M158 (D-164): an attack against the effect's unit (`side`: the record's): the attack's type and ability, the
// attacking unit's state and the attacking model.
bool against_matches(const GameState& s, const RecordAttackFilter& f, const WeaponProfile& profile, Side side,
                     const Unit& attacker, const Model& model, const StrengthAndToughness* st,
                     const AttackFacts* facts = nullptr) {
    if (f.type && *f.type != profile.kind) return false;
    if (!m203_attack_holds(f, profile, facts)) return false;  // M203 (D-233, AT3)
    if (f.ability && !has_ability_of_kind(profile, *f.ability)) return false;
    if (!weapon_of(f, profile)) return false;  // M161 (D-167)
    if (f.fell_back && !attacker.turn_flags.fell_back) return false;
    if (f.attacker && !model_holds(s, *f.attacker, side, attacker, model)) return false;
    if (f.psychic && !psychic_weapon(profile)) return false;
    return s_vs_t_holds(f, st);
}

// M151 (D-153): the filter reads nothing of a target (a grant applied before one is selected).
bool target_free(const RecordAttackFilter& f) {
    return f.target == RecordUnitFilter{} && !f.target_within_objective && f.target_within_in == 0 && !f.target_visible && !f.closest &&
           !f.hidden && !reads_s_vs_t(f) && !f.half_range && !f.cover && !f.against_closest;  // D-233
}

// M151 (D-153): the attacks a grant's filter is about, without a target (the weapon abilities' query).
bool attacker_matches(const GameState& s, const RecordAttackFilter& f, const WeaponProfile& profile, Side owner,
                      const Unit& attacker, const Model& model) {
    if (f.type && *f.type != profile.kind) return false;
    if (!m203_attack_holds(f, profile, nullptr)) return false;  // M203 (D-233, AT3; Codex on PR 204): a fixed D
    if (!weapon_of(f, profile)) return false;  // M161 (D-167)
    if (f.fell_back && !attacker.turn_flags.fell_back) return false;
    if (f.psychic && !psychic_weapon(profile)) return false;
    return !f.attacker || model_holds(s, *f.attacker, owner, attacker, model);
}

bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// M151 (D-153): Black Crusade's weapons: "bolt pistols, boltguns and combi-bolters" (by the weapon's name).
bool black_crusade_weapon(const WeaponProfile& profile) {
    for (const std::string_view n : {"Bolt pistol", "Boltgun", "Combi-bolter"}) {
        if (iequals(profile.name, n)) return true;
    }
    return false;
}

const RecordHandWritten* hand_written_block(const RecordBlock& b, std::string_view name) {
    const auto* h = std::get_if<RecordHandWritten>(&b);
    return h != nullptr && h->name == name ? h : nullptr;
}

// 19.04: a CHARACTER model is leading the unit (its leader part has a model left).
// 19.01: leader and support units both lead their bodyguard unit (M164, D-170: a support unit's "while this model is
// leading a unit", Master of Executions' Warp-sighted Butcher); while one of them has a model left.
bool led(const Unit& unit) {
    return std::any_of(unit.attached.begin(), unit.attached.end(), [&unit](const AttachedUnit& part) {
        return part.role != AttachedRole::Joined && models_left(unit, part) > 0;  // M210 (D-240): not one it only joined
    });
}

// A model of a leader or support unit leading `unit` (19.01; M164, D-170: both lead; M210, D-240: or of one joined to it).
bool is_leader_model(const Unit& unit, ModelId id) { return leading_part_of(unit, id) != nullptr; }

bool any_source_in(const Unit& unit, const RecordAttachment& a) {
    if (a.models.empty()) return true;
    return std::any_of(unit.models.begin(), unit.models.end(), [&a](const Model& m) { return contains(a.models, m.id); });
}

// M158 (D-164): an effect's "while" on the rule's own unit (`own_unit`, its models `own`; null: not on the battlefield).
bool while_holds(const GameState& s, const RecordEffect& e, Side side, const Unit* own_unit,
                 const std::vector<ModelId>& own) {
    if (!e.while_unit && !e.while_on_battlefield) return true;
    if (own_unit == nullptr || s.find_unit(own_unit->id) == nullptr) return false;  // "while ... on the battlefield"
    if (!own.empty() && std::none_of(own_unit->models.begin(), own_unit->models.end(),
                                     [&own](const Model& m) { return contains(own, m.id); })) {
        return false;
    }
    // M206 (D-236): "from": "unit": measured from the whole unit.
    return !e.while_unit ||
           unit_matches(s, *e.while_unit, side, *own_unit, e.while_from_unit ? std::vector<ModelId>{} : own);
}

// M158 (D-164, W3): the effect's "models": only for those models (a read for the whole unit: one of them).
bool effect_models_hold(const GameState& s, const RecordEffect& e, Side side, const Unit& unit, const Model* model) {
    if (!e.models) return true;
    if (model != nullptr) return model_holds(s, *e.models, side, unit, *model);
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&](const Model& m) { return model_holds(s, *e.models, side, unit, m); });
}

// A non-aura effect of attachment `a` for `unit` (and `model`; nullptr: the unit as a whole).
bool own_effect_holds(const GameState& s, const RecordEffect& e, const RecordAttachment& a, const Unit& unit,
                      const Model* model) {
    if (!e.doctrine.empty()) return false;  // M173 (D-180): a doctrine's blocks hold while it is active (for_each_effect)
    if (!e.order.empty()) return false;     // M202 (D-232, OR1): an Order's blocks hold while it affects the unit
    if (!a.unit) {  // the army's: every unit of its side
        if (unit.side != a.side) return false;
        // M158 (D-164): an army's "while" is read on each unit.
        if (!while_holds(s, e, a.side, &unit, {})) return false;
    } else if (*a.unit != unit.id || !any_source_in(unit, a)) {
        return false;
    } else if (!while_holds(s, e, a.side, &unit, a.models)) {
        return false;
    }
    if (!effect_models_hold(s, e, a.side, unit, model)) return false;
    if (e.when == RecordWhen::Led && !led(unit)) return false;
    if (e.when == RecordWhen::WoundsRemaining) {  // M151 (D-153): the model's wounds remaining
        if (model == nullptr || model->wounds_remaining < e.wounds_from || model->wounds_remaining > e.wounds_to) return false;
    }
    switch (e.who) {
        case RecordWho::Unit: return true;
        case RecordWho::Models: return model != nullptr && contains(a.models, model->id);
        case RecordWho::Leaders: return model != nullptr && is_leader_model(unit, model->id);
        case RecordWho::Army: return false;  // M148 (D-150): only a triggered effect's (its persisting entries)
        case RecordWho::Selected: return false;  // M158 (D-164): only through its persisting entries
        case RecordWho::Trigger: return false;   // M164 (D-170): only through its persisting entries
    }
    return false;
}

// The unit holding attachment `a`'s models on the battlefield (`known` when it is that unit).
const Unit* battlefield_holder(const GameState& s, const RecordAttachment& a, const Unit& known, bool known_on_field) {
    if (!a.unit) return nullptr;
    if (*a.unit == known.id) return known_on_field ? &known : nullptr;
    return s.find_unit(*a.unit);
}

// The modifiers another record's effect makes to `rule`'s aura range from model `m` of `su` (Synaptic Linchpin).
void range_modifiers(const GameState& s, const ArmyRulesState& ar, const std::string& rule, Side side, const Unit& su,
                     const Model& m, std::vector<Modifier>& out) {
    for (const std::uint32_t ai : ar.index.range_changers) {  // M214 (D-245): the others change no range
        const RecordAttachment& a = ar.attachments[ai];
        if (a.side != side || !a.unit || *a.unit != su.id || !contains(a.models, m.id)) continue;
        for (const RecordEffect& e : ar.records[a.record].effects) {
            const auto changes = [&rule](const RecordBlock& b) {
                const auto* mod = std::get_if<RecordModify>(&b);
                return mod != nullptr && mod->value == ModifiedValue::AuraRange && mod->rule == rule;
            };
            // M158 (D-164, section 3): an effect that changes this range, while its "while" and "models" hold (from
            // the rule's own models); only such an effect's condition is read here (D-164: it names no aura). M168
            // (D-174): an aura's change is for the units in it (rule_range_bonus_in), not the bearer's.
            if (e.when == RecordWhen::Aura || std::none_of(e.blocks.begin(), e.blocks.end(), changes)) continue;
            if (!while_holds(s, e, side, &su, a.models) || !effect_models_hold(s, e, side, su, &m)) continue;
            for (const RecordBlock& b : e.blocks) {
                if (!changes(b)) continue;
                Modifier x = std::get<RecordModify>(b).modifier;
                x.source.record = a.record;
                out.push_back(x);
            }
        }
    }
    // M165 (D-171): a stratagem's entry on `su` that changes this range (Synaptic Channelling), while it is in force.
    for (const ActiveRuleEffect& x : s.rule_effects) {
        if (x.side != side || x.unit != su.id || x.record >= ar.records.size() || !ar.records[x.record].stratagem) continue;
        const RecordEffect& e = ar.records[x.record].effects.at(x.effect);
        for (const RecordBlock& b : e.blocks) {
            const auto* mod = std::get_if<RecordModify>(&b);
            if (mod == nullptr || mod->value != ModifiedValue::AuraRange || mod->rule != rule) continue;
            Modifier y = mod->modifier;
            y.source.record = x.record;
            out.push_back(y);
        }
    }
}

// M158 (D-164, W3): an aura's "models": the models of `unit` it holds for (`model` alone when one is read).
bool aura_target_model(const GameState& s, const RecordAura& aura, Side side, const Unit& unit, const Model& m,
                       const Model* model) {
    return (model == nullptr || model->id == m.id) && model_holds(s, *aura.models, side, unit, m);
}

bool source_reaches(const GameState& s, const ArmyRulesState& ar, const RuleRecord& r, Side side, const RecordAura& aura,
                    const Unit& su, const Model& m, const Unit& unit, const Model* model) {
    // M203 (D-233, CN4): an aura of no range reaches the units that disembarked from its TRANSPORT this turn (its
    // "models" still read: D-164, W3; Codex on PR 204).
    if (aura.range_in == 0) {
        if (!aura.units.disembarked_from || unit.turn_flags.disembarked_from != su.id) return false;
        return !aura.models || std::any_of(unit.models.begin(), unit.models.end(), [&](const Model& t) {
            return aura_target_model(s, aura, side, unit, t, model);
        });
    }
    std::vector<Modifier> mods;
    range_modifiers(s, ar, r.key.name, side, su, m, mods);
    const float base = inches_to_mm(static_cast<float>(aura.range_in));
    const float range = mods.empty() ? base : apply_distance_modifiers(ModifiedValue::AuraRange, base, mods).value_mm;
    if (aura.models) {  // M158 (D-164): measured to each of the aura's models
        return std::any_of(unit.models.begin(), unit.models.end(), [&](const Model& t) {
            return aura_target_model(s, aura, side, unit, t, model) && bases_within(pose_of(m), pose_of(t), range);
        });
    }
    const BasePose from = pose_of(m);
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&](const Model& t) { return bases_within(from, pose_of(t), range); });
}

// D-148 (own decision): `m` (of the attachment `a`'s models) is given `rule`'s aura range by another record, so it is a
// source of that aura too. M158 (D-164, section 3): only while that effect's "while" and "models" hold.
bool gives_range(const GameState& s, const ArmyRulesState& ar, const RecordAttachment& a, const std::string& rule,
                 Side side, const Unit& su, const Model& m) {
    if (!contains(a.models, m.id)) return false;
    for (const RecordEffect& e : ar.records[a.record].effects) {
        if (e.when == RecordWhen::Aura) continue;  // M168 (D-174): an aura's change is the units' in it
        const bool has = std::any_of(e.blocks.begin(), e.blocks.end(), [&rule](const RecordBlock& b) {
            const auto* mod = std::get_if<RecordModify>(&b);
            return mod != nullptr && mod->value == ModifiedValue::AuraRange && mod->rule == rule;
        });
        if (has && while_holds(s, e, side, &su, a.models) && effect_models_hold(s, e, side, su, &m)) return true;
    }
    return false;
}

bool entry_holds(const GameState& s, const ActiveRuleEffect& x, const RecordEffect& e, const Unit& unit,
                 const Model* model);
bool own_effect_holds(const GameState& s, const RecordEffect& e, const RecordAttachment& a, const Unit& unit,
                      const Model* model);

// M166 (D-172): `unit` is always within `rule`'s aura of its army (side `side`): an "always_in_aura" block of a rule of
// that side holds for it, a passive effect's (no aura: never another aura's reach) or a persisting entry's (Neuroloids'
// selected units).
bool always_in_aura(const GameState& s, const ArmyRulesState& ar, Side side, const std::string& rule, const Unit& unit) {
    const auto names = [&rule](const RecordEffect& e) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), [&rule](const RecordBlock& b) {
            const auto* x = std::get_if<RecordAlwaysInAura>(&b);
            return x != nullptr && x->rule == rule;
        });
    };
    for (const std::uint32_t ai : ar.index.always_in_aura) {  // M214 (D-245): the others have no such block
        const RecordAttachment& a = ar.attachments[ai];
        if (a.side != side || ar.records[a.record].stratagem) continue;
        for (const RecordEffect& e : ar.records[a.record].effects) {
            if (!e.trigger && e.when != RecordWhen::Aura && names(e) && own_effect_holds(s, e, a, unit, nullptr)) return true;
        }
    }
    const BlockKinds kind = block_kinds<RecordAlwaysInAura>();
    for (const ActiveRuleEffect& x : s.rule_effects) {
        if (x.side != side || (ar.index.kinds_of(x.record, x.effect) & kind).none()) continue;
        const RecordEffect& e = ar.records[x.record].effects[x.effect];
        if (names(e) && entry_holds(s, x, e, unit, nullptr)) return true;
    }
    return false;
}

// 22.01: the aura of effect `e` of `r` (attachment `a`'s record, side `side`) reaches `unit` (and `model`) from `su`, the
// unit holding `a`'s models: its conditions on that source and its range (never the "units" filter: aura_holds's).
bool aura_reaches_from(const GameState& s, const ArmyRulesState& ar, const RuleRecord& r, Side side, const RecordEffect& e,
                       const RecordAttachment& a, const Unit& su, const Unit& unit, const Model* model,
                       const std::vector<std::string>* not_from, GrantMemo& memo) {
    const RecordAura& aura = e.aura;
    // M168 (D-174): not from a unit with a keyword of `not_from` (read first, its keywords as written: a source's
    // conditional keywords are not read here).
    if (not_from != nullptr && std::any_of(not_from->begin(), not_from->end(),
                                           [&su](const std::string& k) { return record_keyword(su, k); })) {
        return false;
    }
    if (!while_holds(s, e, side, &su, a.models)) return false;  // M158 (D-164): on the source unit
    // M177 (D-193): "from": "unit" holds while one of the rule's own models (an enhancement's bearer) is in it.
    if (aura.from_unit && !any_source_in(su, a)) return false;
    for (const Model& m : su.models) {
        // M177 (D-193): "from": "unit" measures from every model of the unit.
        if (!aura.from_unit && !a.models.empty() && !contains(a.models, m.id)) continue;
        if (aura.from && !model_matches(*aura.from, su, m)) {
            // D-184: a source only by a conditional keyword (Neurocytes' SYNAPSE while within Synapse Range) is
            // read after the range, which is cheaper: the same answer (both pure), far fewer conditions read.
            if (!has_conditional_keyword(su)) continue;
            if (source_reaches(s, ar, r, side, aura, su, m, unit, model) &&
                model_holds(s, *aura.from, side, su, m, &memo)) {
                return true;
            }
            continue;
        }
        if (aura.from && !model_holds(s, *aura.from, side, su, m)) continue;
        if (source_reaches(s, ar, r, side, aura, su, m, unit, model)) return true;
    }
    return false;
}

// 22.01: `unit` (and `model`; nullptr: the unit as a whole) is within range of the aura of effect `e` of record `ri`
// (side `side`).
bool aura_holds(const GameState& s, const ArmyRulesState& ar, std::uint32_t ri, Side side, const RecordEffect& e,
                const Unit& unit, const Model* model, const std::vector<std::string>* not_from = nullptr) {
    const RecordAura& aura = e.aura;
    if (!unit_matches(s, aura.units, side, unit)) return false;
    const bool on_field = s.find_unit(unit.id) != nullptr;
    if (!on_field) return false;
    const RuleRecord& r = ar.records[ri];
    // M166 (D-172): always within it (Neuroloids).
    if (unit.side == side && always_in_aura(s, ar, side, r.key.name, unit)) return true;
    GrantMemo memo;  // D-184: a source unit's conditional keywords read once
    const auto reaches_from = [&](const RecordAttachment& a, const Unit& su) {
        return aura_reaches_from(s, ar, r, side, e, a, su, unit, model, not_from, memo);
    };
    for (const std::uint32_t ai : ar.index.attached_to(ri, side)) {
        const RecordAttachment& a = ar.attachments[ai];
        if (!a.unit) {
            // M162 (D-168, own decision): an army's aura (a detachment rule's, "within 12\" of one or more HERETIC
            // ASTARTES units from your army") is measured from every unit of its side on the battlefield, by "from".
            for (const Unit& su : s.units) {
                if (su.side == side && reaches_from(a, su)) return true;
            }
            continue;
        }
        const Unit* su = battlefield_holder(s, a, unit, on_field);
        if (su != nullptr && reaches_from(a, *su)) return true;
    }
    // D-148 (own decision): a model another record gives this rule's range (Synaptic Linchpin's "within 9" of the
    // bearer, that unit is within Synapse Range") is a source of it too.
    for (const std::uint32_t ai : ar.index.range_changers) {
        const RecordAttachment& a = ar.attachments[ai];
        if (a.side != side || a.record == ri || !a.unit) continue;
        const Unit* su = battlefield_holder(s, a, unit, on_field);
        if (su != nullptr && not_from != nullptr &&
            std::any_of(not_from->begin(), not_from->end(), [su](const std::string& k) { return record_keyword(*su, k); })) {
            continue;  // M168 (D-174)
        }
        // M158 (D-164): the aura's own "while" on this source too (from the models given its range).
        if (su == nullptr || !while_holds(s, e, side, su, a.models)) continue;
        for (const Model& m : su->models) {
            if (gives_range(s, ar, a, r.key.name, side, *su, m) && source_reaches(s, ar, r, side, aura, *su, m, unit, model)) {
                return true;
            }
        }
    }
    return false;
}

// M188 (D-214, RP2): the attachments of record `ri` (side `side`) through which its passive effect `e` holds for `unit`, by
// the unit their models are in (none: the army's), each once in attachment order: "the bearer can use this ability" is
// each bearer's own use (01.03.01). None found though it holds (always_in_aura, a range given by another record): the
// army's.
std::vector<std::optional<UnitId>> effect_sources(const GameState& s, const ArmyRulesState& ar, std::uint32_t ri, Side side,
                                                  const RecordEffect& e, const Unit& unit) {
    std::vector<std::optional<UnitId>> out;
    const bool on_field = s.find_unit(unit.id) != nullptr;
    GrantMemo memo;
    for (const std::uint32_t ai : ar.index.attached_to(ri, side)) {
        const RecordAttachment& a = ar.attachments[ai];
        if (std::find(out.begin(), out.end(), a.unit) != out.end()) continue;
        if (e.when != RecordWhen::Aura) {
            if (own_effect_holds(s, e, a, unit, nullptr)) out.push_back(a.unit);
            continue;
        }
        const Unit* su = battlefield_holder(s, a, unit, on_field);
        if (su != nullptr && aura_reaches_from(s, ar, ar.records[ri], side, e, a, *su, unit, nullptr, nullptr, memo)) {
            out.push_back(a.unit);
        }
    }
    if (out.empty()) out.emplace_back();
    return out;
}

// M148 (D-150): block `bi` of `e` holds with option `chosen` (0-based; none: no option chosen, or a passive effect).
bool block_holds(const RecordEffect& e, std::size_t bi, std::optional<std::uint32_t> chosen) {
    const std::uint32_t o = bi < e.block_option.size() ? e.block_option[bi] : 0;
    // M161 (D-167): or every option; M168 (D-174): or a set of options (a roll step's dice) holding this one.
    return o == 0 || (chosen && (*chosen == kEveryOption || *chosen + 1 == o || option_set_holds(*chosen, o - 1)));
}

bool entry_subject(const ActiveRuleEffect& x, const Unit& unit, const Model* model);

// M158 (D-164, section 3): the models an entry's "while" measures from: its models (a "models" effect's), else its
// record's source models in its unit (a bearer's, a datasheet's in an attached unit), else every model.
std::vector<ModelId> entry_source_models(const GameState& s, const ActiveRuleEffect& x) {
    if (!x.models.empty() || !s.army_rules) return x.models;
    for (const RecordAttachment& a : s.army_rules->attachments) {
        if (a.record == x.record && a.side == x.side && a.unit == x.unit) return a.models;
    }
    return {};
}

// M148 (D-150): a persisting effect's subject: its unit (none: every unit of its side) and its models.
// M158 (D-164): a "selected" effect's subjects are the units its select step selected (W1); its "while" is read on the
// rule's own unit (an army's: on each unit) and its "models" on the subject's models.
bool entry_holds(const GameState& s, const ActiveRuleEffect& x, const RecordEffect& e, const Unit& unit,
                 const Model* model) {
    // M174 (D-187): an objective's state is the objective's, never a unit's (OB1); a select_feature effect holds for no
    // unit until its feature is selected (TR3).
    if (x.objective) return false;
    if (!x.feature && std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
            return std::holds_alternative<RecordSelectFeature>(st);
        })) {
        return false;
    }
    if (e.while_unit || e.while_on_battlefield) {
        const Unit* own = x.unit ? s.find_unit(*x.unit) : &unit;
        if (!while_holds(s, e, x.side, own, x.unit ? entry_source_models(s, x) : std::vector<ModelId>{})) return false;
    }
    if (!effect_models_hold(s, e, x.side, unit, model)) return false;
    if (e.when == RecordWhen::Aura) {
        // M168 (D-174): a stratagem's aura, from its target unit's models (Swarming Assault: "friendly TYRANIDS units
        // within 6\" of your unit"), while the entry is in force.
        const ArmyRulesState& ar = *s.army_rules;
        const Unit* su = x.unit ? s.find_unit(*x.unit) : nullptr;
        if (su == nullptr || is_destroyed(*su) || s.find_unit(unit.id) == nullptr) return false;
        if (!unit_matches(s, e.aura.units, x.side, unit)) return false;
        return std::any_of(su->models.begin(), su->models.end(), [&](const Model& m) {
            return (!e.aura.from || model_holds(s, *e.aura.from, x.side, *su, m)) &&
                   source_reaches(s, ar, ar.records.at(x.record), x.side, e.aura, *su, m, unit, model);
        });
    }
    if (x.feature) {
        // M174 (D-187, TR3): "While an enemy unit is within an identified terrain feature": the select_feature step's
        // units on the battlefield, one or more of their models within the feature (D-009).
        const auto step = std::find_if(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
            return std::holds_alternative<RecordSelectFeature>(st);
        });
        if (step == e.steps.end() || x.feature->first >= s.terrain.size() ||
            x.feature->second >= s.terrain[x.feature->first].features.size() || s.find_unit(unit.id) == nullptr ||
            !unit_matches(s, std::get<RecordSelectFeature>(*step).units, x.side, unit)) {
            return false;
        }
        const TerrainShape& shape = s.terrain[x.feature->first].features[x.feature->second].shape;
        return std::any_of(unit.models.begin(), unit.models.end(),
                           [&shape](const Model& m) { return within_shape(pose_of(m), shape); });
    }
    if (e.who == RecordWho::Selected) {
        if (std::find(x.selected.begin(), x.selected.end(), unit.id) == x.selected.end()) return false;
        // M188 (D-214, SM1): a model selected: its blocks are that model's alone (none for the unit as a whole).
        return x.selected_models.empty() || (model != nullptr && contains(x.selected_models, model->id));
    }
    return entry_subject(x, unit, model);
}

bool entry_subject(const ActiveRuleEffect& x, const Unit& unit, const Model* model) {
    if (x.unit) {
        if (*x.unit != unit.id) return false;
    } else if (unit.side != x.side) {
        return false;
    }
    if (!x.models.empty()) return model != nullptr && contains(x.models, model->id);
    return true;
}

// Calls f(record index, effect index, effect, option, owner) for each effect that holds for `unit` (and `model`): the
// passive effects, then (M148, D-150) the triggered effects' persisting blocks in the order they were made (app
// 01.02.02), with their chosen option. M158 (D-164): `owner` is the side whose record it is (an aura or a "selected"
// effect can hold for the other side's units): the side its filters are read for.
// M173 (D-180): `pre` picks the effects read before any of their conditions is (a doctrine's own parts are read only
// from effects with a doctrine block, so reading which doctrines are active never reads a "doctrine" condition). M214
// (D-245): from the effect and the kinds of its blocks (RecordIndex), which most readers need alone.
template <typename Pre, typename F>
void for_each_plain_effect(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, Pre&& pre,
                           F&& f) {
    // The passive effects of the records attached to a side (M149, D-151: a stratagem holds only through the entries its
    // uses make, and M148, D-150: a triggered effect through its persisting entries, both below).
    for (const PassiveEffect& p : ar.index.passive) {
        const RecordEffect& e = ar.records[p.record].effects[p.effect];
        if (!pre(e, p.kinds)) continue;
        bool holds = false;
        if (e.when == RecordWhen::Aura) {
            holds = aura_holds(s, ar, p.record, p.side, e, unit, model) && effect_models_hold(s, e, p.side, unit, model);
        } else {
            const std::span<const std::uint32_t> attached = ar.index.attached_to(p.record, p.side);
            holds = std::any_of(attached.begin(), attached.end(), [&](std::uint32_t ai) {
                return own_effect_holds(s, e, ar.attachments[ai], unit, model);
            });
        }
        if (holds) f(p.record, p.effect, e, std::optional<std::uint32_t>{}, p.side);
    }
    // M168b (D-175): an entry in force for the unit that overrides another rule ("instead of any other Synaptic
    // Imperative that is active for your army": Imperative Dominance): that rule's other entries hold not for it.
    std::vector<std::string> overridden;
    for (const ActiveRuleEffect& x : s.rule_effects) {
        if (x.record >= ar.records.size() || x.effect >= ar.records[x.record].effects.size()) continue;
        const RecordEffect& e = ar.records[x.record].effects[x.effect];
        if (!e.overrides.empty() && x.unit == std::optional<UnitId>(unit.id)) overridden.push_back(e.overrides);
    }
    for (const ActiveRuleEffect& x : s.rule_effects) {
        if (x.record >= ar.records.size() || x.effect >= ar.records[x.record].effects.size()) continue;
        const RecordEffect& e = ar.records[x.record].effects[x.effect];
        if (e.blocks.empty() || !pre(e, ar.index.kinds_of(x.record, x.effect)) || !entry_holds(s, x, e, unit, model)) continue;
        if (!overridden.empty() && e.overrides.empty() &&
            std::any_of(overridden.begin(), overridden.end(),
                        [&](const std::string& n) { return iequals(n, record_name(s, x.record)); })) {
            continue;
        }
        f(x.record, x.effect, e, x.option, x.side);
    }
    // M202 (D-232, OR4): COORDINATED ACTION's "Orders affecting one of your units affect the other": the Orders of a unit
    // that shares its Orders with this one hold for it too (each once; none it is affected by itself).
    // OR1: an Order ceases to affect a unit that becomes Battle-shocked; a shared one was not issued to it, so Grim
    // Determination's "Orders issued to this unit" does not keep it.
    if (!ar.index.orders || unit.battle_shocked || !shares_orders(s, unit.id)) return;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> seen;
    for (const ActiveRuleEffect& x : s.rule_effects) {
        if (is_order_entry(ar, x) && x.unit == std::optional<UnitId>(unit.id)) seen.emplace_back(x.record, x.effect);
    }
    for (const ActiveRuleEffect& x : s.rule_effects) {
        if (!is_order_entry(ar, x) || !x.unit || *x.unit == unit.id || x.side != unit.side ||
            !orders_shared(s, unit.id, *x.unit)) {
            continue;
        }
        const std::pair<std::uint32_t, std::uint32_t> def{x.record, x.effect};
        if (std::find(seen.begin(), seen.end(), def) != seen.end()) continue;
        seen.push_back(def);
        const RecordEffect& e = ar.records[x.record].effects[x.effect];
        if (!pre(e, ar.index.kinds_of(x.record, x.effect)) || !effect_models_hold(s, e, x.side, unit, model)) continue;
        f(x.record, x.effect, e, x.option, x.side);
    }
}

// ---- M173 (D-180): Combat Doctrines ----

template <typename T>
bool listed(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

bool has_doctrine_block(const RecordEffect&, const BlockKinds& kinds) {
    return (kinds & block_kinds<RecordDoctrine>()).any();
}

bool doctrines_in_play(const ArmyRulesState& ar) { return ar.index.doctrines; }

// The doctrines the effects that hold for `unit` make active for it in addition to any other ("doctrine_active") and
// those that cannot be active for it ("doctrine_never"), its own side's rules only.
struct DoctrineParts {
    std::vector<std::string> active;
    std::vector<std::string> never;
};

DoctrineParts doctrine_parts(const GameState& s, const ArmyRulesState& ar, const Unit& unit) {
    DoctrineParts out;
    // M214 (D-245): none of them in play: no passive effect with a doctrine block, and no persisting entry of one.
    const BlockKinds kind = block_kinds<RecordDoctrine>();
    if ((ar.index.passive_kinds & kind).none() &&
        std::none_of(s.rule_effects.begin(), s.rule_effects.end(), [&](const ActiveRuleEffect& x) {
            return (ar.index.kinds_of(x.record, x.effect) & kind).any();
        })) {
        return out;
    }
    for_each_plain_effect(s, ar, unit, nullptr, has_doctrine_block,
                          [&](std::uint32_t, std::uint32_t, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                              Side owner) {
                              if (owner != unit.side) return;
                              for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
                                  const auto* d = std::get_if<RecordDoctrine>(&e.blocks[bi]);
                                  if (d == nullptr || !block_holds(e, bi, chosen)) continue;
                                  for (const std::string& n : d->active) {
                                      if (!listed(out.active, n)) out.active.push_back(n);
                                  }
                                  for (const std::string& n : d->never) {
                                      if (!listed(out.never, n)) out.never.push_back(n);
                                  }
                              }
                          });
    return out;
}

// The doctrine an entry is of (none: another effect's entry).
const std::string* entry_doctrine(const ArmyRulesState& ar, const ActiveRuleEffect& x) {
    if (x.record >= ar.records.size() || x.effect >= ar.records[x.record].effects.size()) return nullptr;
    const std::string& n = ar.records[x.record].effects[x.effect].doctrine;
    return n.empty() ? nullptr : &n;
}

bool doctrine_active_for(const GameState& s, const Unit& unit, const std::string& name) {
    if (!s.army_rules) return false;
    const ArmyRulesState& ar = *s.army_rules;
    const DoctrineParts parts = doctrine_parts(s, ar, unit);
    if (listed(parts.never, name)) return false;
    if (listed(parts.active, name)) return true;
    return std::any_of(s.rule_effects.begin(), s.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        const std::string* d = entry_doctrine(ar, x);
        return d != nullptr && *d == name && x.unit == std::optional<UnitId>(unit.id) && x.side == unit.side;
    });
}

// ---- M174 (D-187): entrenched (TR2) and psyker levels (PS1) ----

bool has_entrenched_block(const RecordEffect&, const BlockKinds& kinds) {
    return (kinds & block_kinds<RecordEntrenched>()).any();
}

bool has_psyker_block(const RecordEffect&, const BlockKinds& kinds) {
    return (kinds & block_kinds<RecordPsyker>()).any();
}

// An "entrenched" block of its own side's rules holds for the unit (the effects' conditions read neither "entrenched"
// nor "doctrine": the reader refuses them, so this never loops).
bool entrenched_now(const GameState& s, const Unit& unit) {
    if (!s.army_rules) return false;
    bool out = false;
    for_each_plain_effect(s, *s.army_rules, unit, nullptr, has_entrenched_block,
                          [&](std::uint32_t, std::uint32_t, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                              Side owner) {
                              if (owner != unit.side) return;
                              for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
                                  if (std::holds_alternative<RecordEntrenched>(e.blocks[bi]) && block_holds(e, bi, chosen)) {
                                      out = true;
                                  }
                              }
                          });
    return out;
}

// AS3 (own decision): "your army includes" is the army as mustered: any unit of the side, wherever it is (on the
// battlefield, in Strategic Reserves, embarked, not yet set up) or destroyed; an attached unit includes each part.
bool list_part_matches(const RecordUnitFilter& f, const std::string& name, const std::vector<std::string>& keywords,
                       const std::vector<std::string>& faction) {
    const auto has = [&](const std::string& k) {
        return same_name(name, k) || std::any_of(keywords.begin(), keywords.end(), [&k](const std::string& x) { return iequals(x, k); }) ||
               std::any_of(faction.begin(), faction.end(), [&k](const std::string& x) { return iequals(x, k); });
    };
    return std::all_of(f.keywords.begin(), f.keywords.end(), has) && std::none_of(f.not_keywords.begin(), f.not_keywords.end(), has) &&
           (f.any_keywords.empty() || std::any_of(f.any_keywords.begin(), f.any_keywords.end(), has));
}

bool list_unit_matches(const RecordUnitFilter& f, const Unit& u) {
    if (list_part_matches(f, u.name, u.keywords, u.faction_keywords)) return true;
    return std::any_of(u.attached.begin(), u.attached.end(), [&f](const AttachedUnit& p) {
        return list_part_matches(f, p.name, p.keywords, p.faction_keywords);
    });
}

bool army_includes_holds(const GameState& s, Side side, const RecordUnitFilter& f) {
    const auto of = [&](const Unit& u) { return u.side == side && list_unit_matches(f, u); };
    return std::any_of(s.units.begin(), s.units.end(), of) || std::any_of(s.reserves.begin(), s.reserves.end(), of) ||
           std::any_of(s.undeployed.begin(), s.undeployed.end(), of) ||
           std::any_of(s.embarked.begin(), s.embarked.end(), [&](const EmbarkedUnit& e) { return of(e.unit); });
}

// Calls f(record index, effect index, effect, option, owner) for each effect that holds for `unit` (and `model`):
// for_each_plain_effect's, and (M173, D-180) each Combat Doctrine active for it once (D-180: its entries, then the
// doctrines active in addition; none that cannot be active for it).
// D-184: `pre` picks the effects worth reading (the caller's f would do nothing with the others), so that an effect
// with no block of interest never has its conditions (an aura's reach, a "while") read. With doctrines in play every
// doctrine's effect is read, as before (a doctrine's effects count once each: one skipped would change which is read);
// the other effects only as `pre` picks them (M174, D-187; Codex on PR 141: a T query must not read the conditions of
// an effect that doesn't modify T, such as "a T greater than or equal to this unit's T", which reads T itself).
template <typename Pre, typename F>
void for_each_effect_of(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, Pre&& pre,
                        F&& f) {
    if (!doctrines_in_play(ar)) {
        for_each_plain_effect(s, ar, unit, model, pre, f);
        return;
    }
    const DoctrineParts parts = doctrine_parts(s, ar, unit);
    std::vector<std::string> seen;
    const auto read = [&pre](const RecordEffect& e, const BlockKinds& kinds) { return !e.doctrine.empty() || pre(e, kinds); };
    for_each_plain_effect(s, ar, unit, model, read,
                          [&](std::uint32_t ri, std::uint32_t ei, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                              Side owner) {
                              if (!e.doctrine.empty()) {
                                  if (owner != unit.side || listed(parts.never, e.doctrine) || listed(seen, e.doctrine)) {
                                      return;
                                  }
                                  seen.push_back(e.doctrine);
                                  // D-200: a doctrine is read to count it once, but f sees it only as `pre` picks it
                                  // (the callers that find their block in the effect assume it is there).
                                  if (!pre(e, ar.index.kinds_of(ri, ei))) return;
                              }
                              f(ri, ei, e, chosen, owner);
                          });
    for (const std::string& n : parts.active) {
        if (listed(parts.never, n) || listed(seen, n)) continue;
        seen.push_back(n);
        if (const std::optional<DoctrineRef> d = find_doctrine(ar, unit.side, n)) {
            const RecordEffect& e = ar.records[d->record].effects[d->effect];
            if (pre(e, ar.index.kinds_of(d->record, d->effect))) f(d->record, d->effect, e, std::optional<std::uint32_t>{}, unit.side);
        }
    }
}

template <typename F>
void for_each_effect(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, F&& f) {
    for_each_effect_of(s, ar, unit, model, [](const RecordEffect&, const BlockKinds&) { return true; }, f);
}

// Calls f(record index, owner, block) for each block of each effect that holds for `unit` (and `model`).
template <typename F>
void for_each_owned_block(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, F&& f) {
    for_each_effect(s, ar, unit, model,
                    [&f](std::uint32_t ri, std::uint32_t, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                         Side owner) {
                        for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
                            if (block_holds(e, bi, chosen)) f(ri, owner, e.blocks[bi]);
                        }
                    });
}

// Calls f(record index, block) for each block of each effect that holds for `unit` (and `model`).
template <typename F>
void for_each_block(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, F&& f) {
    for_each_owned_block(s, ar, unit, model, [&f](std::uint32_t ri, Side, const RecordBlock& b) { f(ri, b); });
}

// M214 (D-245): the same for the blocks of the types `T...` only, picked from the index: an effect with none of them is not
// read at all. f sees every block of an effect that has one, as for_each_owned_block_of's.
template <typename... T, typename F>
void for_each_effect_in(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, F&& f) {
    const BlockKinds wanted = block_kinds<T...>();
    for_each_effect_of(s, ar, unit, model,
                       [&wanted](const RecordEffect&, const BlockKinds& kinds) { return (kinds & wanted).any(); }, f);
}

template <typename... T, typename F>
void for_each_owned_block_in(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, F&& f) {
    for_each_effect_in<T...>(s, ar, unit, model,
                             [&f](std::uint32_t ri, std::uint32_t, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                                  Side owner) {
                                 for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
                                     if (block_holds(e, bi, chosen)) f(ri, owner, e.blocks[bi]);
                                 }
                             });
}

template <typename... T, typename F>
void for_each_block_in(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, F&& f) {
    for_each_owned_block_in<T...>(s, ar, unit, model, [&f](std::uint32_t ri, Side, const RecordBlock& b) { f(ri, b); });
}

// D-184: for_each_owned_block for the blocks `relevant` picks only: an effect with none of them is not read at all
// (its conditions never evaluated; f would do nothing with its blocks).
template <typename R, typename F>
void for_each_owned_block_of(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model,
                             R&& relevant, F&& f) {
    const auto pre = [&relevant](const RecordEffect& e, const BlockKinds&) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), relevant);
    };
    for_each_effect_of(s, ar, unit, model, pre,
                       [&](std::uint32_t ri, std::uint32_t, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                           Side owner) {
                           for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
                               if (block_holds(e, bi, chosen)) f(ri, owner, e.blocks[bi]);
                           }
                       });
}

// D-184: for_each_block for the blocks `relevant` picks only.
template <typename R, typename F>
void for_each_block_of(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, R&& relevant,
                       F&& f) {
    for_each_owned_block_of(s, ar, unit, model, relevant, [&f](std::uint32_t ri, Side, const RecordBlock& b) { f(ri, b); });
}

// M147 (D-149): the roll a re-roll or set block is of.
std::optional<RecordRoll> roll_of_block(const RecordBlock& b) {
    if (const auto* r = std::get_if<RecordReroll>(&b)) return r->roll;
    if (const auto* x = std::get_if<RecordSetRoll>(&b)) return x->roll;
    return std::nullopt;
}

const RecordAttackFilter& roll_block_attacks(const RecordBlock& b) {
    if (const auto* r = std::get_if<RecordReroll>(&b)) return r->attacks;
    return std::get<RecordSetRoll>(b).attacks;
}

void add_ref(std::vector<RuleBlockRef>& out, const RuleBlockRef& ref) {
    if (std::find(out.begin(), out.end(), ref) == out.end()) out.push_back(ref);
}

bool is_attack_value(ModifiedValue v) {
    return v == ModifiedValue::Skill || v == ModifiedValue::Strength || v == ModifiedValue::ArmourPenetration ||
           v == ModifiedValue::Damage || v == ModifiedValue::HitRoll || v == ModifiedValue::WoundRoll;
}

Modifier sourced(const Modifier& m, std::uint32_t ri) {
    Modifier x = m;
    x.source.record = ri;
    return x;
}

}  // namespace

bool records_in_play(const GameState& state) noexcept { return rules_of(state) != nullptr; }

bool any_record(const GameState& state, bool RuleRecord::*flag) {
    const ArmyRulesState* ar = rules_of(state);
    return ar != nullptr && std::any_of(ar->records.begin(), ar->records.end(), [flag](const RuleRecord& r) { return r.*flag; });
}

bool unit_entrenched(const GameState& state, const Unit& unit) { return entrenched_now(state, unit); }

PsykerLevel psyker_level(const GameState& state, const Unit& unit) {
    PsykerLevel out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for_each_plain_effect(state, *ar, unit, nullptr, has_psyker_block,
                          [&](std::uint32_t, std::uint32_t, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                              Side owner) {
                              if (owner != unit.side) return;
                              for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
                                  const auto* p = std::get_if<RecordPsyker>(&e.blocks[bi]);
                                  if (p == nullptr || !block_holds(e, bi, chosen)) continue;
                                  out.level = std::max(out.level, p->level);
                                  out.limited = out.limited || p->limit;
                              }
                          });
    return out;
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> feature_candidates(const GameState& state, std::optional<UnitId> unit,
                                                                        const RecordSelectFeature& sf) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    const Unit* u = unit ? state.find_unit(*unit) : nullptr;
    if (u == nullptr || is_destroyed(*u)) return out;
    for (std::uint32_t a = 0; a < state.terrain.size(); ++a) {
        for (std::uint32_t f = 0; f < state.terrain[a].features.size(); ++f) {
            if (!sf.visible || std::any_of(u->models.begin(), u->models.end(), [&](const Model& m) {
                    return feature_visible_to_model(state, m, a, f);
                })) {
                out.emplace_back(a, f);
            }
        }
    }
    return out;
}

std::vector<std::uint32_t> secure_candidates(const GameState& state, Side side, std::optional<UnitId> unit,
                                             const RecordSecure& sec) {
    std::vector<std::uint32_t> out;
    if (!state.mission) return out;
    const Unit* subject = unit ? find_unit_anywhere(state, *unit) : nullptr;
    for (std::uint32_t i = 0; i < state.mission->objectives.size(); ++i) {
        const ObjectiveArea& area = state.mission->objectives[i];
        if (area.secured_by == side) continue;
        const auto controlled = [&] {
            const std::vector<std::uint32_t>& c = subject->controlled_objectives;
            return std::find(c.begin(), c.end(), i) != c.end();
        };
        if (sec.controlled_previous_phase && (subject == nullptr || !controlled())) continue;
        if (sec.no_units && std::any_of(state.units.begin(), state.units.end(), [&](const Unit& v) {
                return !is_destroyed(v) && record_unit_matches(state, *sec.no_units, side, v) &&
                       std::any_of(v.models.begin(), v.models.end(),
                                   [&area](const Model& m) { return model_within_objective(m, area); });
            })) {
            continue;
        }
        out.push_back(i);
    }
    return out;
}

bool feature_visible_to_model(const GameState& state, const Model& observer, std::size_t area, std::size_t feature) {
    if (area >= state.terrain.size() || feature >= state.terrain[area].features.size()) return false;
    // Own decision (D-187, TR3): in 2D, a straight line from the observer's centre to a point inside the feature
    // (shape_inner_point) that crosses no obscuring terrain area (13.10) other than the feature's own and the areas the
    // observer is within; a model within the feature's area sees it.
    const BasePose pose = pose_of(observer);
    if (model_within_area(pose, state.terrain[area])) return true;
    const Position to = shape_inner_point(state.terrain[area].features[feature].shape);
    const oval_detail::Vec p{observer.position.x, observer.position.y};
    const oval_detail::Vec q{to.x, to.y};
    for (std::size_t i = 0; i < state.terrain.size(); ++i) {
        const TerrainArea& a = state.terrain[i];
        if (i == area || !is_obscuring(a) || model_within_area(pose, a)) continue;
        if (segment_shape_distance(p, q, a.shape) <= static_cast<double>(EPS_MM)) return false;
    }
    return true;
}

bool grant_holds_now(const GameState& state, const Unit& unit, const GrantedRule& g) {
    if (!g.effect) return granted_in_effect(unit, g);
    // M161 (D-167, G1): a conditional grant: while its source is in the unit (19.04) and its effect's "while" holds for
    // the unit (measured from the rule's own models: the bearer's), on the battlefield.
    if (!g.sources.empty() && std::none_of(unit.models.begin(), unit.models.end(),
                                           [&g](const Model& m) { return contains(g.sources, m.id); })) {
        return false;
    }
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr || g.record >= ar->records.size() || *g.effect >= ar->records[g.record].effects.size()) return false;
    const RecordEffect& e = ar->records[g.record].effects[*g.effect];
    // M168 (D-174): a stratagem's or a triggered effect's conditional grant (written when it resolves: Ablative
    // Carapace's "if your unit is within range of an objective marker you control ... Feel No Pain 4+ instead") holds
    // while its entry does (the grant is removed with it) and its "while" holds for the unit, of the unit's side.
    if (ar->records[g.record].stratagem || e.trigger) return while_holds(state, e, unit.side, &unit, {});
    return std::any_of(ar->attachments.begin(), ar->attachments.end(), [&](const RecordAttachment& a) {
        if (a.record != g.record) return false;
        if (!a.unit) return a.side == unit.side && while_holds(state, e, a.side, &unit, {});
        return *a.unit == unit.id && while_holds(state, e, a.side, &unit, a.models);
    });
}

bool in_rule_aura(const GameState& state, Side side, std::string_view rule, const Unit& unit,
                  const std::vector<std::string>& not_from) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    for (std::uint32_t ri = 0; ri < ar->records.size(); ++ri) {
        const RuleRecord& r = ar->records[ri];
        if (r.stratagem || r.key.name != rule) continue;
        for (const RecordEffect& e : r.effects) {
            if (e.when == RecordWhen::Aura && !e.trigger &&
                aura_holds(state, *ar, ri, side, e, unit, nullptr, not_from.empty() ? nullptr : &not_from)) {
                return true;
            }
        }
    }
    return false;
}

bool in_rule_aura(const GameState& state, Side side, std::string_view rule, const Unit& unit) {
    return in_rule_aura(state, side, rule, unit, {});
}

bool record_model_matches(const RecordUnitFilter& f, const Unit& unit, const Model& m) { return model_matches(f, unit, m); }

std::vector<ModelId> destroy_candidates(const RecordDestroyModel& step, const Unit& unit) {
    std::vector<ModelId> out;
    for (const Model& m : unit.models) {
        if (model_matches(step.models, unit, m)) out.push_back(m.id);
    }
    return out;
}

std::optional<ActivationRef> unit_activation(const GameState& state, const Unit& unit, std::string_view name) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    for (const RecordAttachment& a : ar->attachments) {
        if (a.side != unit.side || a.unit != unit.id) continue;
        const RuleRecord& rec = ar->records[a.record];
        for (std::uint32_t ei = 0; ei < rec.effects.size(); ++ei) {
            if (rec.effects[ei].activation == name) return ActivationRef{a.record, ei};
        }
    }
    return std::nullopt;
}

ActivationChanges activation_changes(const GameState& state, const Unit& unit, std::string_view name) {
    ActivationChanges out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    const auto pre = [name](const RecordEffect& e, const BlockKinds&) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), [name](const RecordBlock& b) {
            const auto* x = std::get_if<RecordOnActivation>(&b);
            return x != nullptr && x->name == name;
        });
    };
    for_each_effect_of(state, *ar, unit, nullptr, pre,
                       [&](std::uint32_t ri, std::uint32_t ei, const RecordEffect& e, std::optional<std::uint32_t>,
                           Side owner) {
        if (owner != unit.side || e.blocks.empty()) return;
        const auto* x = std::get_if<RecordOnActivation>(&e.blocks.front());
        if (x == nullptr || x->name != name) return;
        if (e.optional) {
            for (const std::optional<UnitId>& source : effect_sources(state, *ar, ri, owner, e, unit)) {
                out.optional.push_back(ActivationOption{ri, ei, x->add, source});
            }
            return;
        }
        if (!x->heal.is_fixed()) {
            // Dice of the same sides added together (own decision, D-214: "heals an additional D3 wounds").
            if (out.heal.is_fixed()) {
                out.heal = x->heal;
            } else if (out.heal.sides == x->heal.sides) {
                out.heal.num_dice = static_cast<std::uint8_t>(out.heal.num_dice + x->heal.num_dice);
            }
        }
        out.add += x->add;
        out.reroll = out.reroll || x->reroll;
        if (std::find(out.records.begin(), out.records.end(), ri) == out.records.end()) out.records.push_back(ri);
    });
    std::sort(out.records.begin(), out.records.end());
    return out;
}

std::optional<ActivationOption> pending_activation_option(const GameState& state) {
    if (!state.flow.rule_running || !records_in_play(state)) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& def = state.army_rules->records.at(res.rule.record).effects.at(res.rule.effect);
    if (def.activation.empty() || res.started || !res.rule.unit) return std::nullopt;
    const Unit* u = state.find_unit(*res.rule.unit);
    if (u == nullptr) u = find_in_reserves_or_aboard(state, *res.rule.unit);
    if (u == nullptr) return std::nullopt;
    for (const ActivationOption& o : activation_changes(state, *u, def.activation).optional) {
        if (std::find(res.activation_asked.begin(), res.activation_asked.end(), ActivationAsked{o.record, o.source}) !=
            res.activation_asked.end()) {
            continue;
        }
        const bool spent = std::any_of(state.rule_uses.begin(), state.rule_uses.end(), [&](const RuleUse& x) {
            return x.record == o.record && x.effect == o.effect && x.side == u->side && x.unit == o.source && !x.option;
        });
        if (!spent) return o;
    }
    return std::nullopt;
}

std::vector<std::pair<UnitId, ModelId>> select_model_candidates(const GameState& state, const TriggeredRule& rule,
                                                                const RecordSelectModel& step) {
    std::vector<std::pair<UnitId, ModelId>> out;
    const Unit* own = rule.unit ? state.find_unit(*rule.unit) : nullptr;
    if (own == nullptr || is_destroyed(*own) || !records_in_play(state)) return out;
    // Measured from the rule's models (its trigger's, else its attachment's: a bearer), or ("from") from its unit's
    // models of that filter ("within 12\" of a CRYPTEK model in your unit").
    std::vector<const Model*> origin;
    std::vector<ModelId> sources = rule.models;
    if (sources.empty() && !step.from) {
        for (const RecordAttachment& a : state.army_rules->attachments) {
            if (a.record == rule.record && a.side == rule.side && a.unit == rule.unit) sources = a.models;
        }
    }
    for (const Model& m : own->models) {
        if (m.wounds_remaining <= 0) continue;
        if (step.from ? model_matches(*step.from, *own, m) : sources.empty() || contains(sources, m.id)) origin.push_back(&m);
    }
    const float range = inches_to_mm(static_cast<float>(step.within_in));
    for (const Unit& u : state.units) {  // on the battlefield, in unit order
        if (u.side != rule.side || is_destroyed(u)) continue;
        for (const Model& m : u.models) {
            if (m.wounds_remaining <= 0 || !model_matches(step.units, u, m)) continue;
            if (step.lost_wounds && !is_wounded(u, m)) continue;
            if (std::none_of(origin.begin(), origin.end(), [&](const Model* o) {
                    return bases_within(pose_of(*o), pose_of(m), range);
                })) {
                continue;
            }
            // "Each model can only be selected for this ability once per turn": not a model an entry of this rule (its
            // side's) in force selected.
            if (step.once_each && std::any_of(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& x) {
                    return x.record == rule.record && x.side == rule.side && contains(x.selected_models, m.id);
                })) {
                continue;
            }
            out.emplace_back(u.id, m.id);
        }
    }
    return out;
}

BattleShockStepRule battle_shock_step_rule(const GameState& state, const Unit& unit) {
    BattleShockStepRule out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    if (state.find_unit(unit.id) == nullptr) return out;  // on the battlefield (an aura's reach)
    for_each_owned_block_in<RecordBattleShockStep>(state, *ar, unit, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        const auto* x = std::get_if<RecordBattleShockStep>(&b);
        if (x == nullptr || owner == unit.side) return;  // the opponent's units (the parser's aura on enemy units)
        out.holds = true;
        if (!out.record) out.record = ri;
        out.add += x->add;
        out.no_other_tests = out.no_other_tests || x->no_other_tests;
        out.wounded_single = out.wounded_single || x->wounded_single;
    });
    return out;
}

bool record_unit_matches(const GameState& state, const RecordUnitFilter& f, Side side, const Unit& unit) {
    return unit_matches(state, f, side, unit);
}

bool record_unit_matches_from(const GameState& state, const RecordUnitFilter& f, Side side, const Unit& unit,
                              const std::vector<ModelId>& own) {
    return unit_matches(state, f, side, unit, own);
}

bool record_unit_matches(const GameState& state, const RecordUnitFilter& f, Side side, const Unit& unit,
                         std::optional<UnitId> owner) {
    if (!f.own) return unit_matches(state, f, side, unit);
    if (!owner || !in_selection(state, side, f.selected, unit.id, owner)) return false;
    RecordUnitFilter rest = f;  // the rest of the filter as usual (the selection holds it, read above with its owner)
    rest.own = false;
    rest.selected.clear();
    return unit_matches(state, rest, side, unit);
}

bool in_named_selection(const GameState& state, Side side, const std::string& name, UnitId unit) {
    return in_selection(state, side, name, unit);
}

std::optional<std::string> rule_move_problem(const GameState& state, const Unit& unit) {
    const std::string u = "unit " + std::to_string(unit.id.v);
    if (state.find_unit(unit.id) == nullptr || is_destroyed(unit)) return "D-152: " + u + " is not on the battlefield";
    if (!std::all_of(unit.models.begin(), unit.models.end(),
                     [&](const Model& m) { return move_mm(state, unit, m).has_value(); })) {
        return "02.02: " + u + " has a model with M '-' and cannot move";
    }
    if (auto p = aircraft_move_problem(unit, "normal")) return p;
    if (is_engaged(state, unit) && !engaged_solely_with_aircraft(state, unit)) {
        return "09.05: a Normal move needs " + u + " to be unengaged";
    }
    if (unit.phase_flags.made_normal_move) {
        return "app 09.05.01 (D-152): " + u + " has made a Normal move this phase (one per phase)";
    }
    return std::nullopt;
}

std::optional<std::string> record_move_step_problem(const GameState& state, const Unit& unit, const RecordEffect& e) {
    if (!has_move_step(e)) return std::nullopt;
    const auto& mv = std::get<RecordMoveStep>(e.steps.back());
    const bool engaged = is_engaged(state, unit) && !engaged_solely_with_aircraft(state, unit);
    const std::string u = "unit " + std::to_string(unit.id.v);
    // M181b (D-199, F3): a Fall Back move of up to its distance (09.07: "ELIGIBLE IF: Your unit is engaged").
    if (mv.fall_back && !engaged) return "09.07 (D-199): a Fall Back move needs " + u + " to be engaged";
    if (!mv.fall_back && (!mv.fall_back_if_engaged || !engaged)) return rule_move_problem(state, unit);
    // "Otherwise, your unit can make a Fall Back move" (09.07): no app 09.05.01 limit (it is no Normal move).
    if (state.find_unit(unit.id) == nullptr || is_destroyed(unit)) return "D-152: " + u + " is not on the battlefield";
    if (!std::all_of(unit.models.begin(), unit.models.end(),
                     [&](const Model& m) { return move_mm(state, unit, m).has_value(); })) {
        return "02.02: " + u + " has a model with M '-' and cannot move";
    }
    return aircraft_move_problem(unit, "fall-back");
}

namespace {

// M204 (D-234, FD1): `m` of `unit`'s records as a modifier: N for each `per_embarked` models embarked within this
// TRANSPORT, rounding down (none: no modifier); otherwise the modifier itself.
void push_characteristic(const GameState& state, const Unit& unit, const RecordModify& m, std::uint32_t ri,
                         RecordValueEffects& out) {
    Modifier x = sourced(m.modifier, ri);
    if (m.per_embarked > 0) {
        int models = 0;
        for (const Unit* e : embarked_units(state, unit.id)) models += static_cast<int>(e->models.size());
        const int times = models / m.per_embarked;
        if (times == 0) return;
        x.amount = DiceExpr::fixed(m.modifier.amount.fixed_value() * times);
    }
    out.modifiers.push_back(x);
}

}  // namespace

RecordValueEffects record_characteristic_effects(const GameState& state, const Unit& unit, const Model& model,
                                                 ModifiedValue value, std::optional<WeaponKind> attack) {
    if (attack) return record_characteristic_effects(state, unit, model, value, SaveAgainst{*attack, false, {}, {}});
    RecordValueEffects out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    // D-184: only the effects with a block about this value are read.
    const auto relevant = [value](const RecordBlock& b) {
        if (const auto* m = std::get_if<RecordModify>(&b)) return m->value == value;
        if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
            return std::find(ig->values.begin(), ig->values.end(), value) != ig->values.end();
        }
        return false;
    };
    for_each_block_of(state, *ar, unit, &model, relevant, [&](std::uint32_t ri, const RecordBlock& b) {
        if (const auto* m = std::get_if<RecordModify>(&b); m != nullptr && m->value == value) {
            if (m->attacks.type || m->attacks.psychic || m->attacks.attacker || m->attacks.damage_at_most != 0 ||
                m->attacks.damage_equal != 0) {
                return;  // M161 (D-167, G3); D-187; D-233
            }
            // M203 (D-233, MD1): "instead of changing it to 0": only while the unit is Battle-shocked.
            if (m->instead_of_battle_shock && !unit.battle_shocked) return;
            push_characteristic(state, unit, *m, ri, out);
        } else if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
            if (std::find(ig->values.begin(), ig->values.end(), value) != ig->values.end()) out.ignore.detrimental = true;
        }
    });
    return out;
}

RecordValueEffects record_characteristic_effects(const GameState& state, const Unit& unit, const Model& model,
                                                 ModifiedValue value, const SaveAgainst& against) {
    RecordValueEffects out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    const auto relevant = [value](const RecordBlock& b) {
        if (const auto* m = std::get_if<RecordModify>(&b)) return m->value == value;
        if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
            return std::find(ig->values.begin(), ig->values.end(), value) != ig->values.end();
        }
        return false;
    };
    // M174 (D-187, SV1): the attacking model, for a modifier against the attacks of models with some keywords.
    const Unit* attacker = against.attacker_unit ? state.find_unit(UnitId{*against.attacker_unit}) : nullptr;
    const Model* attacking = nullptr;
    if (attacker != nullptr && against.attacker_model) {
        for (const Model& m : attacker->models) {
            if (m.id.v == *against.attacker_model) attacking = &m;
        }
    }
    for_each_block_of(state, *ar, unit, &model, relevant, [&](std::uint32_t ri, const RecordBlock& b) {
        if (const auto* m = std::get_if<RecordModify>(&b); m != nullptr && m->value == value) {
            if (m->attacks.type && m->attacks.type != against.kind) return;  // M161 (D-167, G3)
            if (m->attacks.psychic && !against.psychic) return;              // M174 (D-187, SV1)
            // M203 (D-233, AT3): "each time an attack with a Damage characteristic of 1 is allocated" (Fleshmetal Fusion).
            if ((m->attacks.damage_at_most != 0 || m->attacks.damage_equal != 0) &&
                (!against.damage || (m->attacks.damage_at_most != 0 && *against.damage > m->attacks.damage_at_most) ||
                 (m->attacks.damage_equal != 0 && *against.damage != m->attacks.damage_equal))) {
                return;
            }
            if (m->attacks.attacker &&
                (attacking == nullptr || !model_holds(state, *m->attacks.attacker, unit.side, *attacker, *attacking))) {
                return;
            }
            push_characteristic(state, unit, *m, ri, out);
        } else if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
            if (std::find(ig->values.begin(), ig->values.end(), value) != ig->values.end()) out.ignore.detrimental = true;
        }
    });
    // M181 (D-198, F7): Selfless Protector's 4+ invulnerable save against a ranged attack allocated to the model (judged
    // for the attacking unit, which a batch's attacks share).
    if (value == ModifiedValue::InvulnSave && against.kind == WeaponKind::Ranged && attacker != nullptr) {
        if (const std::optional<std::uint32_t> ri = selfless_protector(state, *attacker, unit, &model)) {
            Modifier m;
            m.op = ModifierOp::Set;
            m.amount = DiceExpr::fixed(4);
            out.modifiers.push_back(sourced(m, *ri));
        }
    }
    return out;
}

std::vector<bool> attacker_save_key(const GameState& state, const Unit& target, const Unit& attacker,
                                    const Model& model) {
    std::vector<bool> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    const auto relevant = [](const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        return m != nullptr && (m->value == ModifiedValue::Save || m->value == ModifiedValue::InvulnSave) &&
               m->attacks.attacker.has_value();
    };
    for (const Model& t : target.models) {
        for_each_block_of(state, *ar, target, &t, relevant, [&](std::uint32_t, const RecordBlock& b) {
            const auto* m = std::get_if<RecordModify>(&b);
            if (m == nullptr || !relevant(b)) return;
            out.push_back(model_holds(state, *m->attacks.attacker, target.side, attacker, model));
        });
    }
    return out;
}

namespace {
// The words of option `option` of the effect's choice step.
std::string choice_option_label(const GameState& state, std::uint32_t record, std::uint32_t effect,
                                std::uint32_t option) {
    const std::string fallback = "Option " + std::to_string(option + 1);
    const ArmyRulesState* ar = state.army_rules ? &*state.army_rules : nullptr;
    if (ar == nullptr || record >= ar->records.size()) return fallback;
    const nlohmann::json& j = ar->records[record].json;
    if (!j.contains("effects") || effect >= j.at("effects").size()) return fallback;
    const nlohmann::json& e = j.at("effects").at(effect);
    if (!e.contains("do")) return fallback;
    for (const nlohmann::json& step : e.at("do")) {
        if (!step.is_object() || !step.contains("choose")) continue;
        const nlohmann::json& c = step.at("choose");
        const nlohmann::json& opts = c.is_object() ? c.at("options") : c;  // M151 (D-153): or the object form
        // M168 (D-174): an objective marker of a choice of them (after the named options), numbered from 1.
        if (opts.is_array() && option >= opts.size() && c.is_object() && c.value("objectives", false)) {
            return "objective marker " + std::to_string(option - opts.size() + 1);
        }
        if (!opts.is_array() || option >= opts.size()) return fallback;
        std::string out;
        bool whole = true;
        for (const nlohmann::json& b : opts.at(option)) {
            std::string part;
            if (b.contains("grant") && b.at("grant").contains("weapon_ability")) {
                const nlohmann::json& g = b.at("grant");
                part = "[" + g.at("weapon_ability").get<std::string>() + "]";
                for (char& ch : part) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                // M151 (D-153): the targets it is for.
                if (g.contains("attacks") && g.at("attacks").contains("target")) {
                    const nlohmann::json& t = g.at("attacks").at("target");
                    for (const char* key : {"keywords", "any_keywords"}) {
                        if (!t.contains(key)) continue;
                        std::string list;
                        for (const nlohmann::json& k : t.at(key)) {
                            list += (list.empty() ? "" : (std::string_view(key) == "keywords" ? " and " : " or ")) +
                                    k.get<std::string>();
                        }
                        part += " against " + list + " units";
                    }
                }
            } else if (b.contains("hand_written") && b.at("hand_written") == std::string(kHivePredators)) {
                part = "[PRECISION] for an attack that scores a critical hit against a CHARACTER unit";
            } else {
                // M182a (D-201): a block this label can't word is never shown as raw JSON: the option goes by its name
                // or its number (the client words every block, rule_option_words).
                whole = false;
                continue;
            }
            out += (out.empty() ? "" : ", ") + part;
        }
        if (!whole) out.clear();
        if (out.empty() && c.is_object() && c.contains("names") && option < c.at("names").size()) {
            return c.at("names").at(option).get<std::string>();  // M168 (D-174): an empty option by its name
        }
        if (out.empty()) return fallback;
        if (c.is_object() && c.contains("names") && option < c.at("names").size()) {
            return c.at("names").at(option).get<std::string>() + " (" + out + ")";
        }
        return out;
    }
    return fallback;
}
}  // namespace

std::string rule_option_label(const GameState& state, std::uint32_t record, std::uint32_t effect,
                              std::uint32_t option) {
    if (option == kEveryOption) return "every option";  // M161 (D-167, G6): a rider's "select both abilities"
    if (const RuleResolution* res = state.flow.rule_running ? &*state.flow.rule_running : nullptr;
        (option & kOptionSet) == 0 && res != nullptr && res->rule.record == record && res->rule.effect == effect &&
        !res->faces.empty() &&
        state.army_rules && record < state.army_rules->records.size()) {
        // M168 (D-174): a roll of options' re-roll: the dice it re-rolls (bit k: die k).
        const RecordEffect& e = state.army_rules->records[record].effects.at(effect);
        const auto* roll = res->step < e.steps.size() ? std::get_if<RecordRollStep>(&e.steps[res->step]) : nullptr;
        if (roll != nullptr && roll->option_dice != 0) {
            std::string dice;
            for (std::size_t k = 0; k < res->faces.size(); ++k) {
                if ((option == 0) != ((option & (1u << k)) == 0)) continue;
                dice += (dice.empty() ? "" : " and ") + std::string("the ") + std::to_string(res->faces[k]);
            }
            return option == 0 ? "Keep the dice (" + dice + ")" : "Re-roll " + dice;
        }
    }
    if (const RuleResolution* res = state.flow.rule_running ? &*state.flow.rule_running : nullptr;
        res != nullptr && res->rule.record == record && res->rule.effect == effect && state.army_rules &&
        record < state.army_rules->records.size()) {
        const RecordEffect& e = state.army_rules->records[record].effects.at(effect);
        const RecordStep* st = res->step < e.steps.size() ? &e.steps[res->step] : nullptr;
        if (st != nullptr && std::holds_alternative<RecordHeal>(*st) && !e.activation.empty() && option < 2 &&
            !res->started) {
            // M188 (D-214, RP2): an optional change's use before the roll.
            if (const std::optional<ActivationOption> o = pending_activation_option(state)) {
                std::string n = record_name(state, o->record);
                // Several bearers are asked one after the other: each named by its unit.
                const Unit* subject = res->rule.unit ? state.find_unit(*res->rule.unit) : nullptr;
                if (o->source && subject != nullptr) {
                    const std::vector<ActivationOption> all = activation_changes(state, *subject, e.activation).optional;
                    const auto same = [&o](const ActivationOption& x) { return x.record == o->record && x.effect == o->effect; };
                    const Unit* bearer = state.find_unit(*o->source);
                    if (bearer != nullptr && std::count_if(all.begin(), all.end(), same) > 1) {
                        n += " of " + bearer->name + " (unit " + std::to_string(bearer->id.v) + ")";
                    }
                }
                return option == 0 ? "Don't use " + n
                                   : "Use " + n + " (" + std::to_string(o->add) + " additional wound" +
                                         (o->add == 1 ? "" : "s") + ")";
            }
        }
        if (st != nullptr && std::holds_alternative<RecordHeal>(*st) && !e.activation.empty() && option < 2) {
            // M188 (D-214, RP2): an activation's re-roll: keep the dice, or re-roll them.
            std::string dice;
            for (const int f : res->faces) dice += (dice.empty() ? "" : " and ") + std::string("the ") + std::to_string(f);
            return option == 0 ? "Keep the dice" + (dice.empty() ? std::string() : " (" + dice + ")") : "Re-roll the dice";
        }
        if (const auto* sm = st != nullptr ? std::get_if<RecordSelectModel>(st) : nullptr) {
            // M188 (D-214, SM1): the model selected, and its unit.
            const auto c = select_model_candidates(state, res->rule, *sm);
            if (option < c.size()) {
                const Unit* u = state.find_unit(c[option].first);
                const Model* m = u != nullptr ? find_model(*u, c[option].second) : nullptr;
                if (m != nullptr) return m->type_name + " (model " + std::to_string(m->id.v) + ") of " + u->name;
            }
        }
    }
    if (const RuleResolution* res = state.flow.rule_running ? &*state.flow.rule_running : nullptr;
        res != nullptr && res->rule.record == record && res->rule.effect == effect && state.army_rules &&
        record < state.army_rules->records.size()) {
        // M173 (D-180): a doctrine step's option: the doctrine.
        const RecordEffect& e = state.army_rules->records[record].effects.at(effect);
        // M202 (D-232, OR2): an issue_order step's option: an Order, its unit and its OFFICER, or no more Orders (last).
        if (const auto* io = res->step < e.steps.size() ? std::get_if<RecordIssueOrder>(&e.steps[res->step]) : nullptr;
            io != nullptr && !res->order_unit) {
            const std::vector<OrderIssue> c = order_issues(state, *res, *io);
            if (option == c.size()) return "issue no more Orders";
            if (option < c.size()) {
                const Unit* to = state.find_unit(c[option].unit);
                std::string label = c[option].order.name + " to " + (to != nullptr ? to->name : std::string("a unit")) +
                                    " (unit " + std::to_string(c[option].unit.v) + ")";
                if (c[option].officer) {
                    const Model* m = find_model(state, *c[option].officer);
                    label += ", issued by " + (m != nullptr ? m->type_name : std::string("its OFFICER")) + " (model " +
                             std::to_string(c[option].officer->v) + ")";
                }
                return label;
            }
        }
        const auto* d = res->step < e.steps.size() ? std::get_if<RecordDoctrineStep>(&e.steps[res->step]) : nullptr;
        if (d != nullptr) {
            std::vector<std::string> opts = d->doctrines;
            if (opts.empty()) {
                for (const DoctrineRef& x : side_doctrines(*state.army_rules, res->rule.side)) opts.push_back(x.name);
            }
            if (option < opts.size()) return "the " + opts[option] + " doctrine";
        }
    }
    if (const RuleResolution* res = state.flow.rule_running ? &*state.flow.rule_running : nullptr;
        res != nullptr && res->rule.record == record && res->rule.effect == effect && state.army_rules &&
        record < state.army_rules->records.size()) {
        // M168 (D-174): a destroy_model step's pick: the model (one), or how many (several). M210 (D-240, LA3): with
        // counted dice, after they are rolled.
        const RecordEffect& e = state.army_rules->records[record].effects.at(effect);
        const auto* d = res->step < e.steps.size() ? std::get_if<RecordDestroyModel>(&e.steps[res->step]) : nullptr;
        if (d != nullptr && res->started != d->counted) d = nullptr;
        const Unit* u = d != nullptr && res->rule.unit ? state.find_unit(*res->rule.unit) : nullptr;
        if (u != nullptr) {
            const std::vector<ModelId> c = destroy_candidates(*d, *u);
            if (d->up_to == 1 && option < c.size()) {
                const Model* m = find_model(*u, c[option]);
                return (m != nullptr ? m->type_name : std::string("model")) + " (model " + std::to_string(c[option].v) + ")";
            }
            if (d->up_to != 1) return std::to_string(option + 1) + (option == 0 ? " model" : " models");
        }
    }
    if (const RuleResolution* res = state.flow.rule_running ? &*state.flow.rule_running : nullptr;
        res != nullptr && res->rule.record == record && res->rule.effect == effect && state.army_rules &&
        record < state.army_rules->records.size()) {
        // M174 (D-187): a select_feature step's feature (TR3), a secure step's objective (OB1).
        const RecordEffect& e = state.army_rules->records[record].effects.at(effect);
        const RecordStep* st = res->step < e.steps.size() ? &e.steps[res->step] : nullptr;
        if (const auto* sf = st != nullptr ? std::get_if<RecordSelectFeature>(st) : nullptr) {
            const auto c = feature_candidates(state, res->rule.unit, *sf);
            if (option < c.size()) {
                return state.terrain[c[option].first].name + ": " + state.terrain[c[option].first].features[c[option].second].name;
            }
        }
        if (const auto* sec = st != nullptr ? std::get_if<RecordSecure>(st) : nullptr; sec != nullptr && state.mission) {
            const auto c = secure_candidates(state, res->rule.side, res->rule.unit, *sec);
            if (option < c.size()) return "objective " + state.mission->objectives[c[option]].name;
        }
    }
    if ((option & kOptionSet) != 0) {
        // M168 (D-174): a set of options (a roll of options' dice), each named.
        std::string out;
        for (std::uint32_t k = 0; k < 31; ++k) {
            if (option_set_holds(option, k)) out += (out.empty() ? "" : " and ") + choice_option_label(state, record, effect, k);
        }
        return out;
    }
    return choice_option_label(state, record, effect, option);
}

int record_hazard_modifier(const GameState& state, const Unit& unit, const Model& model, const WeaponProfile& profile) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return 0;
    int total = 0;
    const auto relevant = [](const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        return m != nullptr && m->value == ModifiedValue::HazardRoll;
    };
    for_each_owned_block_of(state, *ar, unit, &model, relevant, [&](std::uint32_t, Side owner, const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        if (m == nullptr || m->value != ModifiedValue::HazardRoll) return;
        if (!attacker_matches(state, m->attacks, profile, owner, unit, model)) return;
        const int n = m->modifier.amount.fixed_value();
        total += m->modifier.op == ModifierOp::Subtract ? -n : n;
    });
    return total;
}

std::optional<float> record_weapon_range_mm(const GameState& state, const Unit& unit, const Model& model,
                                            const WeaponProfile& profile) {
    if (!profile.range_mm) return std::nullopt;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return profile.range_mm;
    std::vector<Modifier> mods;
    const auto relevant = [](const RecordBlock& b) {  // D-184: only the effects that modify a Range are read
        const auto* m = std::get_if<RecordModify>(&b);
        return m != nullptr && m->value == ModifiedValue::Range;
    };
    for_each_owned_block_of(state, *ar, unit, &model, relevant, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        if (m == nullptr || m->value != ModifiedValue::Range || m->attacks.against) return;
        if (!attacker_matches(state, m->attacks, profile, owner, unit, model)) return;
        mods.push_back(sourced(m->modifier, ri));
    });
    if (mods.empty()) return profile.range_mm;
    const int inches = static_cast<int>(*profile.range_mm / MM_PER_INCH + 0.5f);
    return inches_to_mm(static_cast<float>(apply_modifiers(ModifiedValue::Range, inches, mods, {}).value));
}

std::optional<DiceExpr> record_weapon_attacks(const GameState& state, const Unit& unit, const Model& model,
                                              const WeaponProfile& profile, const AttackFacts* facts) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::vector<Modifier> mods;
    for_each_block_in<RecordModify>(state, *ar, unit, &model, [&](std::uint32_t ri, const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        if (m == nullptr || m->value != ModifiedValue::Attacks || m->attacks.against) return;
        if (m->attacks.type && *m->attacks.type != profile.kind) return;
        if (m->attacks.ability && !has_ability_of_kind(profile, *m->attacks.ability)) return;  // M149 (D-151)
        if (m->attacks.fell_back && !unit.turn_flags.fell_back) return;  // M158 (D-164): "if this unit Fell Back"
        if (m->attacks.psychic && !psychic_weapon(profile)) return;      // M158 (D-164): the [PSYCHIC] weapons' A (22.03)
        if (!weapon_of(m->attacks, profile)) return;                      // M161 (D-167): a weapon by name
        // M203 (D-233, AT3): "within half range", "the target has the benefit of cover" (the selection's facts) and the
        // attack's fixed D (Codex on PR 204: every part of the filter, as attack_matches reads it).
        if (!m203_attack_holds(m->attacks, profile, facts)) return;
        if (!m->per.empty()) {
            // M174 (D-187, CN3): N for each unit of the filter within its distance of the attacking model (Pious
            // Fervour: "+1 A for each enemy unit within 6\" of this model"), at most `per_max`.
            RecordUnitFilter per = m->per.front();
            const float range = static_cast<float>(per.within_in) * MM_PER_INCH;
            per.within_in = 0;
            int count = 0;
            for (const Unit& v : state.units) {
                if (v.id == unit.id || is_destroyed(v) || !unit_matches(state, per, unit.side, v)) continue;
                const bool near = std::any_of(v.models.begin(), v.models.end(), [&](const Model& o) {
                    return bases_within(pose_of(o), pose_of(model), range);
                });
                if (near) ++count;
            }
            int total = m->modifier.amount.fixed_value() * count;
            if (m->per_max > 0) total = std::min(total, m->per_max);
            if (total == 0) return;
            Modifier x = sourced(m->modifier, ri);
            x.amount = DiceExpr::fixed(total);
            mods.push_back(x);
            return;
        }
        mods.push_back(sourced(m->modifier, ri));
    });
    if (mods.empty()) return std::nullopt;
    if (profile.attacks.is_fixed()) {
        return DiceExpr::fixed(apply_modifiers(ModifiedValue::Attacks, profile.attacks.fixed_value(), mods).value);
    }
    return apply_dice_modifiers(ModifiedValue::Attacks, profile.attacks, mods).value;  // D3 with +1: D3+1 (02.02.03)
}

bool RecordAttackEffects::empty() const {
    return granted.empty() && modifiers.empty() && ignore.empty() && critical_hit_on == 6 && critical_wound_on == 6 &&
           critical_hit_on_success == 6 && critical_wound_on_success == 6 &&
           roll_rules.empty() && !precision_on_critical_hit && !devastating_count && critical_wound_ap.empty() &&
           snap_hits_on == 6 && removed.empty() && !rapid_fire_full_range;
}

bool RecordAttackEffects::removes(const WeaponAbility& kind) const {
    return std::any_of(removed.begin(), removed.end(), [&kind](const WeaponAbility& r) { return r.index() == kind.index(); });
}

std::vector<Modifier> RecordAttackEffects::of(ModifiedValue value) const {
    std::vector<Modifier> out;
    for (const auto& [v, m] : modifiers) {
        if (v == value) out.push_back(m);
    }
    return out;
}

IgnoreModifiers RecordAttackEffects::ignores(ModifiedValue value) const {
    return IgnoreModifiers{std::find(ignore.begin(), ignore.end(), value) != ignore.end()};
}

namespace {

// M158 (D-164): the attack filter a block of an attacker's effect reads (none: a hand-written one).
const RecordAttackFilter* attack_filter_of(const RecordBlock& b) {
    if (const auto* m = std::get_if<RecordModify>(&b)) return &m->attacks;
    if (const auto* g = std::get_if<RecordGrant>(&b)) return &g->attacks;
    if (const auto* c = std::get_if<RecordCritical>(&b)) return &c->attacks;
    if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) return &ig->attacks;
    if (std::holds_alternative<RecordReroll>(b) || std::holds_alternative<RecordSetRoll>(b)) return &roll_block_attacks(b);
    if (const auto* rf = std::get_if<RecordRapidFireRange>(&b)) return &rf->attacks;  // D-189 (Codex on PR 150)
    if (const auto* rm = std::get_if<RecordRemoveAbility>(&b)) return &rm->attacks;   // D-189: no target, so first
    return nullptr;
}

bool needs_s_beats_t(const RecordBlock& b) {
    const RecordAttackFilter* f = attack_filter_of(b);
    return f != nullptr && reads_s_vs_t(*f);
}

}  // namespace

// M203 (D-233, AT4): "each time an enemy model makes an attack, if your unit is its closest eligible target, subtract 1
// from the Hit roll" (COURAGEOUS DIVERSION, read literally: D-230 section 6): the "against": "closest" modifiers of each
// unit of the attacking model's enemies that is its closest eligible target (visible to it, and no other enemy unit
// visible to it closer: D-010), whatever the attack targets. Read only while a record in play has one.
void closest_against(const GameState& state, const ArmyRulesState& ar, const Unit& attacker, const Model& model,
                     const WeaponProfile& profile, const AttackFacts* facts,
                     std::vector<std::pair<ModifiedValue, Modifier>>& against) {
    if (!any_record(state, &RuleRecord::reads_against_closest)) return;
    for (const Unit& u : state.units) {
        if (u.side == attacker.side || is_destroyed(u)) continue;
        bool reads = false;
        for_each_owned_block_in<RecordModify>(state, ar, u, nullptr, [&](std::uint32_t, Side, const RecordBlock& b) {
            const auto* m = std::get_if<RecordModify>(&b);
            reads = reads || (m != nullptr && m->attacks.against_closest);
        });
        if (!reads || !unit_visible_to_model(state, model, u) || !closest_target(state, u, attacker, model)) continue;
        for_each_owned_block_in<RecordModify>(state, ar, u, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
            const auto* m = std::get_if<RecordModify>(&b);
            if (m == nullptr || !m->attacks.against_closest || !is_attack_value(m->value)) return;
            if (!against_matches(state, m->attacks, profile, owner, attacker, model, nullptr, facts)) return;
            against.emplace_back(m->value, sourced(m->modifier, ri));
        });
    }
}

RecordAttackEffects record_attack_effects(const GameState& state, const Unit& attacker, const Model& model,
                                          const WeaponProfile& profile, const Unit& target, const AttackFacts* facts) {
    RecordAttackEffects out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    // The attacker's effects: its attacks' values, granted abilities, critical thresholds, ignored modifiers.
    // M158 (D-164): in two passes: the blocks that read whether the attack's S beats the target's T come second, once
    // the S is known (the first pass's and the target's modifiers of it).
    // M158 (D-164): each filter is read for the side whose record it is (`owner`).
    const auto attacker_block = [&](std::uint32_t ri, Side owner, const RecordBlock& b, bool second,
                                    const StrengthAndToughness* st) {
        if (needs_s_beats_t(b) != second) return;
        if (const auto* ow = std::get_if<RecordOverwatch>(&b); ow != nullptr && ow->hits_on != 0) {
            out.snap_hits_on = std::min(out.snap_hits_on, ow->hits_on);  // M161 (D-167, S2): the attacker's own
            return;
        }
        if (const auto* m = std::get_if<RecordModify>(&b)) {
            if (is_attack_value(m->value) && !m->attacks.against &&
                attack_matches(state, m->attacks, profile, target, owner, attacker, model, st, facts)) {
                if (m->attacks.critical_wound) {  // M161 (D-167, G5): the AP of a critical wound's attack only
                    out.critical_wound_ap.push_back(sourced(m->modifier, ri));
                    return;
                }
                out.modifiers.emplace_back(m->value, sourced(m->modifier, ri));
            }
        } else if (const auto* rm = std::get_if<RecordRemoveAbility>(&b)) {
            // M174b (D-189, WA1): "Do not have [Heavy]" (Walking Fortress), wherever the weapon has it.
            if (!attack_matches(state, rm->attacks, profile, target, owner, attacker, model, st, facts)) return;
            if (!out.removes(rm->ability)) out.removed.push_back(rm->ability);
        } else if (const auto* hr = std::get_if<RecordHalfRange>(&b)) {
            // M203 (D-233, AT3): "that target is always considered to be within half range" (Close-range Titan Killer).
            if (attack_matches(state, hr->attacks, profile, target, owner, attacker, model, st)) out.always_half_range = true;
        } else if (const auto* rf = std::get_if<RecordRapidFireRange>(&b)) {
            // M174b (D-189, WA1): [RAPID FIRE] up to the attack's maximum range (Codex Fire-Patterns).
            if (attack_matches(state, rf->attacks, profile, target, owner, attacker, model, st, facts)) out.rapid_fire_full_range = true;
        } else if (const auto* g = std::get_if<RecordGrant>(&b)) {
            if (!g->weapon_ability || (g->weapons && *g->weapons != profile.kind)) return;
            // M151 (D-153): the attacks it is granted for (Hyper Adaptations: against these targets).
            if (!attack_matches(state, g->attacks, profile, target, owner, attacker, model, st, facts)) return;
            const WeaponAbility& a = *g->weapon_ability;
            const bool own = std::find(profile.abilities.begin(), profile.abilities.end(), a) != profile.abilities.end();
            if (!own && std::find(out.granted.begin(), out.granted.end(), a) == out.granted.end()) out.granted.push_back(a);
        } else if (hand_written_block(b, kHivePredators) != nullptr) {
            // M151 (D-153): Hive Predators: TYRANIDS models' attacks against a CHARACTER unit.
            if (model_has_keyword(attacker, model, "TYRANIDS") && has_keyword(target, "CHARACTER")) {
                out.precision_on_critical_hit = true;
            }
        } else if (const auto* c = std::get_if<RecordCritical>(&b)) {
            if (!attack_matches(state, c->attacks, profile, target, owner, attacker, model, st, facts)) return;
            int& on = c->wound ? (c->successful ? out.critical_wound_on_success : out.critical_wound_on)
                               : (c->successful ? out.critical_hit_on_success : out.critical_hit_on);
            on = std::min(on, c->on);
        } else if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
            if (!attack_matches(state, ig->attacks, profile, target, owner, attacker, model, st, facts)) return;
            for (const ModifiedValue v : ig->values) {
                if (is_attack_value(v) && std::find(out.ignore.begin(), out.ignore.end(), v) == out.ignore.end()) {
                    out.ignore.push_back(v);
                }
            }
        }
    };
    // M214 (D-245): the blocks attacker_block reads, and those whose filter can read S against T (attack_filter_of's).
    const auto attacker_pass = [&](auto&& f) {
        for_each_owned_block_in<RecordModify, RecordGrant, RecordCritical, RecordIgnoreModifiers, RecordRemoveAbility,
                                RecordHalfRange, RecordRapidFireRange, RecordOverwatch, RecordHandWritten, RecordReroll,
                                RecordSetRoll>(state, *ar, attacker, &model, f);
    };
    bool any_second = false;
    attacker_pass([&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        any_second = any_second || needs_s_beats_t(b);
        attacker_block(ri, owner, b, false, nullptr);
    });
    // The target's: attacks against it (05.04.02 Modifying Damage, and the others' values), of the attack's type.
    std::vector<std::pair<ModifiedValue, Modifier>> against;
    const auto against_block = [&](std::uint32_t ri, Side owner, const RecordBlock& b, bool second,
                                   const StrengthAndToughness* st) {
        const auto* m = std::get_if<RecordModify>(&b);
        if (m == nullptr || !m->attacks.against || !is_attack_value(m->value)) return;
        if (reads_s_vs_t(m->attacks) != second) return;
        // M158 (D-164): the attack's type and ability, the attacking model and unit (the record is the target's).
        if (m->attacks.against_closest) return;  // M203 (D-233, AT4): read below, whatever the attack targets
        if (!against_matches(state, m->attacks, profile, owner, attacker, model, st, facts)) return;
        against.emplace_back(m->value, sourced(m->modifier, ri));
    };
    for_each_owned_block_in<RecordModify>(state, *ar, target, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        any_second = any_second || (m != nullptr && m->attacks.against && reads_s_vs_t(m->attacks));
        against_block(ri, owner, b, false, nullptr);
    });
    closest_against(state, *ar, attacker, model, profile, facts, against);  // M203 (D-233, AT4)
    std::optional<StrengthAndToughness> known;
    if (any_second) {
        std::vector<Modifier> s_mods = out.of(ModifiedValue::Strength);
        for (const auto& [v, m] : against) {
            if (v == ModifiedValue::Strength) s_mods.push_back(m);
        }
        // 05.02: both as modified; the S as attack_values resolves it (02.02.02: the attacker's ignored modifiers).
        const int s =
            apply_modifiers(ModifiedValue::Strength, profile.strength, s_mods, out.ignores(ModifiedValue::Strength)).value;
        // M174 (D-187): the second pass with both known (S greater than, less than or at most T).
        known = StrengthAndToughness{s, target_toughness(state, target)};
        attacker_pass([&](std::uint32_t ri, Side owner, const RecordBlock& b) { attacker_block(ri, owner, b, true, &*known); });
    }
    // M147 (D-149): the re-rolls and roll changes of its hit, wound and damage rolls (the attacker's own).
    for_each_effect_in<RecordReroll, RecordSetRoll>(state, *ar, attacker, &model,
                    [&](std::uint32_t ri, std::uint32_t ei, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                        Side owner) {
        for (std::uint32_t bi = 0; bi < e.blocks.size(); ++bi) {
            if (!block_holds(e, bi, chosen)) continue;
            const std::optional<RecordRoll> roll = roll_of_block(e.blocks[bi]);
            if (!roll || (*roll != RecordRoll::Hit && *roll != RecordRoll::Wound && *roll != RecordRoll::Damage)) continue;
            if (!attack_matches(state, roll_block_attacks(e.blocks[bi]), profile, target, owner, attacker, model,
                                known ? &*known : nullptr, facts)) {
                continue;
            }
            add_ref(out.roll_rules, RuleBlockRef{ri, ei, bi});
        }
    });
    // M151 (D-153): Black Crusade: [DEVASTATING WOUNDS] for its unit's bolt weapons while the entry's count is below 6
    // (decided when the batch is gathered; the batch's mortal wounds are counted, D-153).
    if (black_crusade_weapon(profile)) {
        const bool own = std::any_of(profile.abilities.begin(), profile.abilities.end(), [](const WeaponAbility& a) {
            return std::holds_alternative<ability::DevastatingWounds>(a);
        });
        for (const ActiveRuleEffect& x : state.rule_effects) {
            if (own || out.devastating_count || x.record >= ar->records.size() || x.effect >= ar->records[x.record].effects.size()) {
                continue;
            }
            const RecordEffect& e = ar->records[x.record].effects[x.effect];
            if (!entry_holds(state, x, e, attacker, &model) || x.wounds >= kBlackCrusadeWounds) continue;
            for (std::uint32_t bi = 0; bi < e.blocks.size(); ++bi) {
                if (hand_written_block(e.blocks[bi], kBlackCrusade) == nullptr || !block_holds(e, bi, x.option)) continue;
                const WeaponAbility dw = ability::DevastatingWounds{};
                if (std::find(out.granted.begin(), out.granted.end(), dw) == out.granted.end()) out.granted.push_back(dw);
                out.devastating_count = RuleBlockRef{x.record, x.effect, bi};
                break;
            }
        }
    }
    out.modifiers.insert(out.modifiers.end(), against.begin(), against.end());
    if (known) {
        against.clear();
        for_each_owned_block_in<RecordModify>(state, *ar, target, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
            against_block(ri, owner, b, true, &*known);
        });
        out.modifiers.insert(out.modifiers.end(), against.begin(), against.end());
    }
    return out;
}

void add_record_weapon_abilities(const GameState& state, const Unit& unit, const Model& model,
                                 const WeaponProfile& profile, WeaponAbilities& out) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return;
    const auto relevant = [](const RecordBlock& b) {  // D-184: only the effects that grant a weapon ability are read
        const auto* g = std::get_if<RecordGrant>(&b);
        return (g != nullptr && g->weapon_ability.has_value()) || std::holds_alternative<RecordRemoveAbility>(b);
    };
    for_each_owned_block_of(state, *ar, unit, &model, relevant, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        if (const auto* r = std::get_if<RecordRemoveAbility>(&b)) {
            // M174b (D-189, WA1): "Do not have [Heavy]" (its filter reads no target).
            if (!out.removed(r->ability) && attacker_matches(state, r->attacks, profile, owner, unit, model)) {
                out.remove(SourcedAbility{r->ability, ModifierSource{std::nullopt, ri}});
            }
            return;
        }
        const auto* g = std::get_if<RecordGrant>(&b);
        if (g == nullptr || !g->weapon_ability || (g->weapons && *g->weapons != profile.kind)) return;
        // M151 (D-153): a grant for some targets only is decided with its target (record_attack_effects).
        if (!target_free(g->attacks) || !attacker_matches(state, g->attacks, profile, owner, unit, model)) return;
        const WeaponAbility& a = *g->weapon_ability;
        if (std::find(profile.abilities.begin(), profile.abilities.end(), a) != profile.abilities.end()) return;
        for (const SourcedAbility& x : out.granted()) {
            if (x.ability == a) return;
        }
        out.grant(SourcedAbility{a, ModifierSource{std::nullopt, ri}});
    });
}

bool record_may_grant(const GameState& state, Side side, const WeaponAbility& kind) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    for (const RecordAttachment& a : ar->attachments) {
        if (a.side != side) continue;
        for (const RecordEffect& e : ar->records[a.record].effects) {
            for (const RecordBlock& b : e.blocks) {
                const auto* g = std::get_if<RecordGrant>(&b);
                if (g != nullptr && g->weapon_ability && g->weapon_ability->index() == kind.index()) return true;
            }
        }
    }
    return false;
}

bool record_cover(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool cover = false;
    bool none = false;
    const auto relevant = [](const RecordBlock& b) {  // D-184: only the effects about cover are read
        return std::holds_alternative<RecordCover>(b) || std::holds_alternative<RecordNoCover>(b);
    };
    for_each_block_of(state, *ar, unit, nullptr, relevant, [&](std::uint32_t, const RecordBlock& b) {
        cover = cover || std::holds_alternative<RecordCover>(b);
        none = none || std::holds_alternative<RecordNoCover>(b);  // M161 (D-167, G4)
    });
    return cover && !none;
}

bool record_blast_fewer(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool fewer = false;
    for_each_block_in<RecordBlast>(state, *ar, unit, nullptr, [&fewer](std::uint32_t, const RecordBlock& b) {
        fewer = fewer || std::holds_alternative<RecordBlast>(b);
    });
    return fewer;
}

int record_selection_times(const GameState& state, const Unit& unit, const std::string& as) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr || as.empty()) return 1;
    int times = 1;
    for_each_block_in<RecordSelectedUpTo>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        if (const auto* x = std::get_if<RecordSelectedUpTo>(&b); x != nullptr && x->as == as) times = std::max(times, x->times);
    });
    return times;
}

bool record_no_cover(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool none = false;
    for_each_block_in<RecordNoCover>(state, *ar, unit, nullptr, [&none](std::uint32_t, const RecordBlock& b) {
        none = none || std::holds_alternative<RecordNoCover>(b);
    });
    return none;
}

bool record_denies_cover(const GameState& state, const Unit& attacker, const Model& model, const WeaponProfile& profile,
                         const Unit& target) {
    if (rules_of(state) == nullptr) return false;
    if (record_no_cover(state, target)) return true;
    return record_attack_effects(state, attacker, model, profile, target).grants<ability::IgnoresCover>();
}

std::vector<std::uint32_t> battle_shock_dice_records(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return {};
    std::vector<std::uint32_t> out;
    for_each_block_in<RecordRollChange>(state, *ar, unit, nullptr, [&out](std::uint32_t ri, const RecordBlock& b) {
        const auto* c = std::get_if<RecordRollChange>(&b);
        if (c != nullptr && c->dice > 2 && std::find(out.begin(), out.end(), ri) == out.end()) out.push_back(ri);
    });
    return out;
}

std::vector<AuraInPlay> auras_in_play(const GameState& state) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return {};
    std::vector<AuraInPlay> out;
    for (std::uint32_t ri = 0; ri < ar->records.size(); ++ri) {
        const RuleRecord& r = ar->records[ri];
        if (r.stratagem) continue;
        for (std::uint32_t ei = 0; ei < r.effects.size(); ++ei) {
            const RecordEffect& e = r.effects[ei];
            if (e.when != RecordWhen::Aura || e.trigger || e.aura.range_in == 0) continue;  // D-233: no circle
            for (const Side side : {Side::A, Side::B}) {
                AuraInPlay aura{ri, ei, side, {}, {}};
                const auto add_source = [&](const Unit& su, const Model& m) {
                    for (const AuraSourceModel& x : aura.sources) {
                        if (x.model == m.id) return;
                    }
                    std::vector<Modifier> mods;
                    range_modifiers(state, *ar, r.key.name, side, su, m, mods);
                    const float base = inches_to_mm(static_cast<float>(e.aura.range_in));
                    const float range =
                        mods.empty() ? base : apply_distance_modifiers(ModifiedValue::AuraRange, base, mods).value_mm;
                    aura.sources.push_back(AuraSourceModel{m.id, range});
                };
                for (const RecordAttachment& a : ar->attachments) {
                    if (a.side != side) continue;
                    if (!a.unit) {  // M162 (D-168): an army's aura, from every unit of its side (as aura_holds)
                        if (a.record != ri) continue;
                        for (const Unit& su : state.units) {
                            if (su.side != side || !while_holds(state, e, side, &su, a.models)) continue;
                            for (const Model& m : su.models) {
                                if (e.aura.from && !model_holds(state, *e.aura.from, side, su, m)) continue;
                                add_source(su, m);
                            }
                        }
                        continue;
                    }
                    const Unit* su = state.find_unit(*a.unit);
                    // M158 (D-164): the aura's "while" on each source unit (from its rule's own models), as aura_holds.
                    if (su == nullptr || !while_holds(state, e, side, su, a.models)) continue;
                    // Its own sources, then (D-148) a model another record gives this rule's range.
                    if (a.record != ri) {
                        for (const Model& m : su->models) {
                            if (gives_range(state, *ar, a, r.key.name, side, *su, m)) add_source(*su, m);
                        }
                        continue;
                    }
                    if (e.aura.from_unit && !any_source_in(*su, a)) continue;  // M177 (D-193): its bearer gone
                    for (const Model& m : su->models) {
                        if (!e.aura.from_unit && !a.models.empty() && !contains(a.models, m.id)) continue;
                        if (e.aura.from && !model_holds(state, *e.aura.from, side, *su, m)) continue;
                        add_source(*su, m);
                    }
                }
                if (aura.sources.empty()) continue;
                for (const Unit& u : state.units) {
                    if (aura_holds(state, *ar, ri, side, e, u, nullptr)) aura.affected.push_back(u.id);
                }
                out.push_back(std::move(aura));
            }
        }
    }
    return out;
}

std::vector<RecordInEffect> records_in_effect(const GameState& state, const Unit& unit, const Model* model) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return {};
    std::vector<RecordInEffect> out;
    for_each_effect(state, *ar, unit, model,
                    [&out](std::uint32_t ri, std::uint32_t ei, const RecordEffect&, std::optional<std::uint32_t> chosen,
                           Side) {
                        // Compared field by field: GCC 13's -O3 flags a local RecordInEffect compared whole
                        // (-Wmaybe-uninitialized on its optional, a false positive -Werror makes fatal).
                        const auto same = [&](const RecordInEffect& r) {
                            return r.record == ri && r.effect == ei && r.option == chosen;
                        };
                        if (std::none_of(out.begin(), out.end(), same)) out.push_back(RecordInEffect{ri, ei, chosen});
                    });
    return out;
}

std::vector<Modifier> record_test_modifiers(const GameState& state, const Unit& unit, bool battle_shock) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return {};
    std::vector<Modifier> out;
    for_each_block_in<RecordModify>(state, *ar, unit, nullptr, [&](std::uint32_t ri, const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        if (m == nullptr || m->value != ModifiedValue::BattleShockRoll || (!battle_shock && !m->leadership_tests)) return;
        out.push_back(sourced(m->modifier, ri));
    });
    return out;
}

int battle_shock_dice(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return 2;
    int dice = 2;
    for_each_block_in<RecordRollChange>(state, *ar, unit, nullptr, [&dice](std::uint32_t, const RecordBlock& b) {
        if (const auto* c = std::get_if<RecordRollChange>(&b)) dice = std::max(dice, c->dice);
    });
    return dice;
}

// ---- M150 (D-152) ----

std::optional<std::string> record_targetable_problem(const GameState& state, const Model& model, const Unit& target) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    int limit = 0;  // the smallest that holds, in inches
    for_each_block_in<RecordTargetableWithin>(state, *ar, target, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        const auto* x = std::get_if<RecordTargetableWithin>(&b);
        if (x == nullptr) return;
        const int in = x->lone_operative_in != 0 && lone_operative_mm(state, target) ? x->lone_operative_in : x->in;
        limit = limit == 0 ? in : std::min(limit, in);
    });
    if (limit == 0) return std::nullopt;
    const std::optional<float> d = model_distance_to_unit(pose_of(model), target);
    if (d && within(*d, inches_to_mm(static_cast<float>(limit)))) return std::nullopt;
    return "04.02 (D-167): unit " + std::to_string(target.id.v) + " can only be selected as the target of a ranged attack by a model "
           "within " + std::to_string(limit) + "\" of it (a rule)";
}

bool record_overwatch_forbidden(const GameState& state, const Unit& target) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    for_each_block_in<RecordOverwatch>(state, *ar, target, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        if (const auto* x = std::get_if<RecordOverwatch>(&b)) out = out || x->forbidden;
    });
    return out;
}

namespace {
bool allocated_damage_block(const RecordEffect& e, const RecordBlock& b) {
    const auto* m = std::get_if<RecordModify>(&b);
    return m != nullptr && e.who == RecordWho::Models && !e.trigger && m->value == ModifiedValue::Damage &&
           m->attacks.against;
}
}  // namespace

int record_allocated_damage(const GameState& state, const Unit& unit, ModelId model, int damage) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return damage;
    const auto it = std::find_if(unit.models.begin(), unit.models.end(), [model](const Model& m) { return m.id == model; });
    if (it == unit.models.end()) return damage;
    std::vector<Modifier> mods;
    for_each_effect_in<RecordModify>(state, *ar, unit, &*it,
                    [&](std::uint32_t ri, std::uint32_t, const RecordEffect& e, std::optional<std::uint32_t> chosen, Side) {
                        for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
                            if (!block_holds(e, bi, chosen) || !allocated_damage_block(e, e.blocks[bi])) continue;
                            Modifier x = std::get<RecordModify>(e.blocks[bi]).modifier;
                            x.source.record = ri;
                            mods.push_back(x);
                        }
                    });
    if (mods.empty()) return damage;
    return apply_modifiers(ModifiedValue::Damage, damage, mods).value;
}

std::function<int(const Unit&, ModelId, int)> record_damage_adjust(const GameState& state) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return {};
    const bool any = std::any_of(ar->attachments.begin(), ar->attachments.end(), [ar](const RecordAttachment& a) {
        for (const RecordEffect& e : ar->records[a.record].effects) {
            for (const RecordBlock& b : e.blocks) {
                if (allocated_damage_block(e, b)) return true;
            }
        }
        return false;
    });
    if (!any) return {};
    return [&state](const Unit& u, ModelId m, int d) { return record_allocated_damage(state, u, m, d); };
}

bool record_leadership_reroll(const GameState& state, const Unit& unit, bool battle_shock) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    const RecordRoll roll = battle_shock ? RecordRoll::BattleShock : RecordRoll::Leadership;
    bool out = false;
    for_each_block_in<RecordReroll>(state, *ar, unit, nullptr, [&out, roll](std::uint32_t, const RecordBlock& b) {
        const auto* r = std::get_if<RecordReroll>(&b);
        out = out || (r != nullptr && r->roll == roll);
    });
    return out;
}

std::vector<RecordRider> record_riders(const GameState& state, const Unit& unit, std::uint32_t record) {
    std::vector<RecordRider> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr || record >= ar->records.size()) return out;
    const std::string& name = ar->records[record].key.name;
    for_each_block_in<RecordRider>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        const auto* x = std::get_if<RecordRider>(&b);
        if (x != nullptr && !x->army && iequals_ascii(x->rule, name)) out.push_back(*x);  // M166: not an army's
    });
    return out;
}

std::vector<RecordRider> army_riders(const GameState& state, Side side, std::uint32_t record) {
    std::vector<RecordRider> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr || record >= ar->records.size()) return out;
    const std::string& name = ar->records[record].key.name;
    std::vector<std::uint32_t> seen;
    for (const Unit& u : state.units) {
        if (u.side != side || is_destroyed(u)) continue;
        for_each_owned_block_in<RecordRider>(state, *ar, u, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
            const auto* x = std::get_if<RecordRider>(&b);
            if (x == nullptr || !x->army || owner != side || !iequals_ascii(x->rule, name)) return;
            if (std::find(seen.begin(), seen.end(), ri) != seen.end()) return;
            seen.push_back(ri);
            out.push_back(*x);
        });
    }
    return out;
}

bool record_ineligible(const GameState& state, const Unit& unit, bool charge) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    for_each_block_in<RecordIneligible>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        if (const auto* x = std::get_if<RecordIneligible>(&b)) out = out || (charge ? x->charge : x->shoot);
    });
    return out;
}

std::optional<int> record_transport_spaces(const GameState& state, const Unit& unit, const Model& model,
                                           const Unit* transport) {
    const std::optional<RecordTransportSpaceInForce> x = record_transport_space(state, unit, model, transport);
    return x ? std::optional<int>(x->spaces) : std::nullopt;
}

std::optional<RecordTransportSpaceInForce> record_transport_space(const GameState& state, const Unit& unit,
                                                                  const Model& model, const Unit* transport) {
    std::optional<RecordTransportSpaceInForce> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    const auto relevant = [](const RecordBlock& b) { return std::holds_alternative<RecordTransportSpaces>(b); };
    for_each_block_of(state, *ar, unit, &model, relevant, [&](std::uint32_t, const RecordBlock& b) {
        const auto* x = std::get_if<RecordTransportSpaces>(&b);  // f sees every block of a relevant effect
        if (x == nullptr || !model_matches(x->models, unit, model)) return;
        // M204 (D-234, FD1): only within a TRANSPORT of its filter ("an ASTRA MILITARUM TRANSPORT").
        if (x->transports && (transport == nullptr || !unit_matches(state, *x->transports, unit.side, *transport))) return;
        if (!out) out = RecordTransportSpaceInForce{x->spaces, x->firing_deck, {}};
        out->spaces = std::max(out->spaces, x->spaces);
        out->firing_deck = std::max(out->firing_deck, x->firing_deck);
        for (const std::string& k : x->as_keywords) out->as_keywords.push_back(k);
    });
    return out;
}

bool record_embarks_as_bodyguard(const GameState& state, const Unit& unit, const Model& model) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    const auto relevant = [](const RecordBlock& b) { return std::holds_alternative<RecordEmbarkAsBodyguard>(b); };
    for_each_block_of(state, *ar, unit, &model, relevant, [&](std::uint32_t, const RecordBlock&) { out = true; });
    return out;
}

bool record_no_embark(const GameState& state, const Unit& transport) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    const auto relevant = [](const RecordBlock& b) { return std::holds_alternative<RecordNoEmbark>(b); };
    for_each_block_of(state, *ar, transport, nullptr, relevant, [&](std::uint32_t, const RecordBlock&) { out = true; });
    return out;
}

std::vector<RecordDisembark> record_disembark_modes(const GameState& state, const Unit& transport) {
    std::vector<RecordDisembark> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    const auto relevant = [](const RecordBlock& b) {
        const auto* d = std::get_if<RecordDisembark>(&b);
        return d != nullptr && d->mode;
    };
    for_each_block_of(state, *ar, transport, nullptr, relevant, [&](std::uint32_t, const RecordBlock& b) {
        const auto* d = std::get_if<RecordDisembark>(&b);
        if (d != nullptr && d->mode && std::find(out.begin(), out.end(), *d) == out.end()) out.push_back(*d);
    });
    return out;
}

std::optional<std::uint32_t> record_no_stratagems(const GameState& state, const Unit& unit, Stratagem s) {
    std::optional<std::uint32_t> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    const std::optional<std::uint32_t> faction = stratagem_record(s);
    const auto relevant = [](const RecordBlock& b) { return std::holds_alternative<RecordNoStratagems>(b); };
    for_each_block_of(state, *ar, unit, nullptr, relevant, [&](std::uint32_t ri, const RecordBlock& b) {
        const auto* xp = std::get_if<RecordNoStratagems>(&b);
        if (out || xp == nullptr) return;
        const RecordNoStratagems& x = *xp;
        const bool named = faction ? (*faction < ar->records.size() &&
                                      std::find(x.wahapedia.begin(), x.wahapedia.end(), ar->records[*faction].key.id) !=
                                          x.wahapedia.end())
                                   : std::find(x.core.begin(), x.core.end(), std::string(stratagem_key(s))) != x.core.end();
        if (x.all || named) out = ri;
    });
    return out;
}

std::optional<RecordExplosivesRange> record_explosives(const GameState& state, const Unit& unit) {
    std::optional<RecordExplosivesRange> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    const auto pre = [](const RecordEffect& e, const BlockKinds&) {
        return std::any_of(e.blocks.begin(), e.blocks.end(),
                           [](const RecordBlock& b) { return std::holds_alternative<RecordExplosives>(b); });
    };
    for_each_effect_of(state, *ar, unit, nullptr, pre,
                       [&](std::uint32_t ri, std::uint32_t ei, const RecordEffect& e, std::optional<std::uint32_t>, Side side) {
                           const auto it = std::find_if(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
                               return std::holds_alternative<RecordExplosives>(b);
                           });
                           const auto& x = std::get<RecordExplosives>(*it);
                           const RuleUse use{ri, ei, side, unit.id, e.limit};
                           // 01.03.01: once per battle (Gheistskull): spent once used beyond 15.05's 8".
                           if (e.limit != RuleLimit::None &&
                               std::find(state.rule_uses.begin(), state.rule_uses.end(), use) != state.rule_uses.end()) {
                               return;
                           }
                           if (!out || x.range_in > out->range_in) out = RecordExplosivesRange{x.range_in, use};
                       });
    return out;
}

bool embarked_targets_in_play(const GameState& state) {
    const ArmyRulesState* ar = rules_of(state);
    return ar != nullptr && std::any_of(ar->records.begin(), ar->records.end(), [](const RuleRecord& r) {
               return r.stratagem && r.stratagem->target.embarked;
           });
}

bool record_disembark_within(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    const auto relevant = [](const RecordBlock& b) {
        const auto* d = std::get_if<RecordDisembark>(&b);
        return d != nullptr && d->within;
    };
    for_each_block_of(state, *ar, unit, nullptr, relevant, [&](std::uint32_t, const RecordBlock&) { out = true; });
    return out;
}

bool record_disembarks_after_advance(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    const auto relevant = [](const RecordBlock& b) {
        const auto* d = std::get_if<RecordDisembark>(&b);
        return d != nullptr && d->after_advance;
    };
    for_each_block_of(state, *ar, unit, nullptr, relevant, [&](std::uint32_t, const RecordBlock&) { out = true; });
    return out;
}

bool record_cannot_embark(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    for_each_block_in<RecordIneligible>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        if (const auto* x = std::get_if<RecordIneligible>(&b)) out = out || x->embark;
    });
    return out;
}

bool record_cannot_fall_back(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    for_each_block_in<RecordIneligible>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        if (const auto* x = std::get_if<RecordIneligible>(&b)) out = out || x->fall_back;
    });
    return out;
}

RecordEligible record_eligibility(const GameState& state, const Unit& unit) {
    RecordEligible out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for_each_block_in<RecordEligible>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        const auto* e = std::get_if<RecordEligible>(&b);
        if (e == nullptr) return;
        out.action_after_advance = out.action_after_advance || e->action_after_advance;
        out.action_after_fall_back = out.action_after_fall_back || e->action_after_fall_back;
        out.action_engaged = out.action_engaged || e->action_engaged;
        out.action_battle_shocked = out.action_battle_shocked || e->action_battle_shocked;
        out.shoot_after_action = out.shoot_after_action || e->shoot_after_action;
    });
    return out;
}

bool record_eligible_after(const GameState& state, const Unit& unit, bool charge, MoveType move) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool eligible = false;
    for_each_block_in<RecordEligible>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        const auto* e = std::get_if<RecordEligible>(&b);
        if (e == nullptr) return;
        if (move == MoveType::Advance) eligible = eligible || (charge ? e->charge_after_advance : e->shoot_after_advance);
        if (move == MoveType::FallBack) eligible = eligible || (charge ? e->charge_after_fall_back : e->shoot_after_fall_back);
    });
    return eligible;
}

bool record_charges_after_rapid_disembark(const GameState& state, const Unit& unit, const Unit& disembarking) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool eligible = false;
    for_each_block_in<RecordEligible>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        const auto* e = std::get_if<RecordEligible>(&b);
        // M178 (D-195, F1): only for the disembarking units of its filter.
        eligible = eligible || (e != nullptr && e->charge_after_rapid_disembark &&
                                (!e->disembarking ||
                                 record_unit_matches(state, *e->disembarking, unit.side, disembarking)));
    });
    return eligible;
}

int record_charge_bonus(const GameState& state, const Unit& unit, const std::vector<UnitId>& targets, bool widest) {
    if (rules_of(state) == nullptr) return 0;
    const std::vector<Modifier> mods = record_charge_modifiers(state, unit, targets, widest);
    if (mods.empty()) return 0;
    // M160 (D-166, M1): its detrimental modifiers ignored where a record says so (Siege Crawler).
    const IgnoreModifiers ignore = record_roll_effects(state, unit, ModifiedValue::ChargeRoll).ignore;
    return roll_modifiers(ModifiedValue::ChargeRoll, mods, ignore).applied_net(ModifiedValue::ChargeRoll);
}

std::vector<Modifier> record_charge_modifiers(const GameState& state, const Unit& unit,
                                              const std::vector<UnitId>& targets, bool widest) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return {};
    std::vector<Modifier> out;
    bool alone_negative = false;
    for_each_owned_block_in<RecordModify>(state, *ar, unit, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        if (m == nullptr || m->value != ModifiedValue::ChargeRoll || m->charge_against) return;
        if (!m->per.empty()) {
            // M163 (D-169): N for each other unit of the filter (of the record's side), at most `per_max`.
            int count = 0;
            for (const Unit& v : state.units) {
                if (v.id != unit.id && v.side == owner && !is_destroyed(v) && unit_matches(state, m->per.front(), owner, v)) {
                    ++count;
                }
            }
            int total = m->modifier.amount.fixed_value() * count;
            if (m->per_max > 0) total = std::min(total, m->per_max);
            if (total == 0) return;
            Modifier x = sourced(m->modifier, ri);
            x.amount = DiceExpr::fixed(total);
            out.push_back(x);
            return;
        }
        if (!m->charge_target) {
            out.push_back(sourced(m->modifier, ri));  // M160 (D-166, M1): of every Charge roll made for the unit
            return;
        }
        // M158 (D-164): the target's filter is read for the record's side.
        const bool selected = std::any_of(targets.begin(), targets.end(), [&](UnitId t) {
            const Unit* u = state.find_unit(t);
            return u != nullptr && u->side != unit.side && unit_matches(state, *m->charge_target, owner, *u);
        });
        if (selected && !(widest && !improves(ModifiedValue::ChargeRoll, m->modifier))) out.push_back(sourced(m->modifier, ri));
    });
    // M163 (D-169): the modifiers of each selected target's records "against" the Charge rolls that select it (Siegecraft).
    for (const UnitId t : targets) {
        if (widest) break;  // a target's penalty narrows only the sets that select it
        const Unit* target = state.find_unit(t);
        if (target == nullptr || target->side == unit.side) continue;
        for_each_owned_block_in<RecordModify>(state, *ar, *target, nullptr, [&](std::uint32_t ri, Side, const RecordBlock& b) {
            const auto* m = std::get_if<RecordModify>(&b);
            if (m == nullptr || m->value != ModifiedValue::ChargeRoll || !m->charge_against) return;
            out.push_back(sourced(m->modifier, ri));
            alone_negative = alone_negative || m->alone_negative;
        });
    }
    if (alone_negative) {
        // Not cumulative with the roll's other negative modifiers (own decision: the most negative one applies).
        int worst = 0;
        for (const Modifier& m : out) {
            if (m.op == ModifierOp::Subtract) worst = std::max(worst, m.amount.fixed_value());
        }
        bool kept = false;
        std::erase_if(out, [&](const Modifier& m) {
            if (m.op != ModifierOp::Subtract) return false;
            if (!kept && m.amount.fixed_value() == worst) {
                kept = true;
                return false;
            }
            return true;
        });
    }
    return out;
}

bool record_objective_mode(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    for_each_block_in<RecordConsolidation>(state, *ar, unit, nullptr, [&out](std::uint32_t, const RecordBlock& b) {
        if (const auto* c = std::get_if<RecordConsolidation>(&b)) out = out || c->objective_mode;
    });
    return out;
}

std::optional<RecordConsolidation> record_consolidation(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<RecordConsolidation> out;
    for_each_block_in<RecordConsolidation>(state, *ar, unit, nullptr, [&out](std::uint32_t, const RecordBlock& b) {
        // M160 (D-166, M5): the block with a Normal move instead (a distance alone is record_fight_move_distance's).
        if (const auto* c = std::get_if<RecordConsolidation>(&b); c != nullptr && !out && c->normal_move_in != 0) out = *c;
    });
    return out;
}

// ---- M147 (D-149) ----

std::vector<RuleBlockRef> record_roll_rules(const GameState& state, const Unit& unit, const Model* model,
                                            RecordRoll roll) {
    std::vector<RuleBlockRef> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    const auto collect = [&](const Model* m) {
        for_each_effect_in<RecordReroll, RecordSetRoll>(state, *ar, unit, m,
                        [&](std::uint32_t ri, std::uint32_t ei, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                            Side) {
            for (std::uint32_t bi = 0; bi < e.blocks.size(); ++bi) {
                if (block_holds(e, bi, chosen) && roll_of_block(e.blocks[bi]) == roll) add_ref(out, RuleBlockRef{ri, ei, bi});
            }
        });
    };
    if (model != nullptr) {
        collect(model);
    } else {
        // D-149 (own decision): a roll made for the unit is made for each of its models: a bearer's rule holds for it.
        collect(nullptr);
        for (const Model& m : unit.models) collect(&m);
        std::sort(out.begin(), out.end(), [](const RuleBlockRef& a, const RuleBlockRef& b) {
            return std::tie(a.record, a.effect, a.block) < std::tie(b.record, b.effect, b.block);
        });
    }
    return out;
}

const RecordEffect& record_effect(const GameState& state, const RuleBlockRef& ref) {
    return state.army_rules->records.at(ref.record).effects.at(ref.effect);
}

const RecordBlock& record_block(const GameState& state, const RuleBlockRef& ref) {
    return record_effect(state, ref).blocks.at(ref.block);
}

bool roll_rule_optional(const GameState& state, const RuleBlockRef& ref) {
    if (record_effect(state, ref).optional) return true;
    // M175 (D-191, F4): setting a die is always the roller's decision (D-149), a stratagem's set too (Sudden Onslaught's
    // "can change", whose effect has no "decision"): a mandatory set would never be offered nor made.
    if (std::holds_alternative<RecordSetRoll>(record_block(state, ref))) return true;
    const auto* r = std::get_if<RecordReroll>(&record_block(state, ref));
    return r != nullptr && r->optional;
}

int rule_range_bonus_in(const GameState& state, Side side, const std::string& rule, const Unit& su,
                        const std::vector<ModelId>& models) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return 0;
    int best = 0;
    for (const Model& m : su.models) {
        if (!models.empty() && !contains(models, m.id)) continue;
        std::vector<Modifier> mods;
        range_modifiers(state, *ar, rule, side, su, m, mods);
        int add = 0;
        for (const Modifier& x : mods) {
            if (x.op == ModifierOp::Add && x.amount.is_fixed()) add += x.amount.fixed_value();
            if (x.op == ModifierOp::Subtract && x.amount.is_fixed()) add -= x.amount.fixed_value();
        }
        best = std::max(best, add);
    }
    // M168 (D-174): an aura's change to this rule's range for `su` (Biophagic Flow: "while a friendly HARVESTER model is
    // within 12\" of the bearer, ... within 9\" instead of one within 6\"").
    int aura = 0;
    for (std::uint32_t ri = 0; ri < ar->records.size(); ++ri) {
        for (const RecordEffect& e : ar->records[ri].effects) {
            if (e.when != RecordWhen::Aura || e.trigger) continue;
            for (const RecordBlock& b : e.blocks) {
                const auto* mod = std::get_if<RecordModify>(&b);
                if (mod == nullptr || mod->value != ModifiedValue::AuraRange || mod->rule != rule ||
                    !mod->modifier.amount.is_fixed() || !aura_holds(state, *ar, ri, side, e, su, nullptr)) {
                    continue;
                }
                const int n = mod->modifier.amount.fixed_value();
                aura = std::max(aura, mod->modifier.op == ModifierOp::Subtract ? -n : n);
            }
        }
    }
    return best + aura;
}

std::string record_name(const GameState& state, std::uint32_t record) {
    const RuleRecord& r = state.army_rules->records.at(record);
    for (const SideInventory& inv : state.army_rules->sides) {
        for (const InventoryRule& rule : inv.rules) {
            if (record_is_for(r, rule.key)) return rule.name;
        }
    }
    return r.key.name.empty() ? std::string("a rule") : r.key.name;
}

const RecordMarks* record_marks(const GameState& state, Side side) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return nullptr;
    for (const RecordAttachment& a : ar->attachments) {
        if (a.side == side && ar->records[a.record].marks) return &*ar->records[a.record].marks;
    }
    return nullptr;
}

std::optional<UnitId> record_use_unit(const GameState& state, std::uint32_t record, Side side, UnitId unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    for (const RecordAttachment& a : ar->attachments) {
        if (a.record == record && a.side == side && a.unit == unit) return unit;
    }
    return std::nullopt;  // the army's (a detachment rule)
}

std::optional<RecordFightOnDeathInForce> record_fight_on_death(const GameState& state, const Unit& unit, bool by_melee,
                                                               const Model* model) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<RecordFightOnDeathInForce> out;
    for_each_owned_block_in<RecordFightOnDeath>(state, *ar, unit, model, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        const auto* f = std::get_if<RecordFightOnDeath>(&b);
        if (f == nullptr || f->shoot || (f->melee && !by_melee)) return;  // M204 (D-234): a shoot on death is not
        int on = 0;  // M159 (D-165, T13): no roll
        if (f->roll) {
            int modifier = 0;
            for (const RecordFightOnDeathModifier& m : f->modifiers) {
                if (unit_matches(state, m.unit_if, owner, unit)) modifier += m.add;
            }
            on = std::max(1, f->on - modifier);
        }
        const bool better = !out || (out->on != 0 && (on == 0 || on < out->on));
        if (better) out = RecordFightOnDeathInForce{on, ri, f->with_unit};
    });
    return out;
}

// ---- M204 (D-234): shooting on death and Deadly Demise's success ----

std::optional<RecordShootOnDeathInForce> record_shoot_on_death(const GameState& state, const Unit& unit,
                                                               const Model& model) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<RecordShootOnDeathInForce> out;
    for_each_owned_block_in<RecordFightOnDeath>(state, *ar, unit, &model, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        const auto* f = std::get_if<RecordFightOnDeath>(&b);
        if (f == nullptr || !f->shoot || owner != unit.side) return;
        if (!out || f->on < out->on) out = RecordShootOnDeathInForce{f->on, ri, f->at_destroyer, f->normal_only, f->shooting_phase};
    });
    return out;
}

int record_deadly_demise_need(const GameState& state, const Unit& unit, const Model& model,
                              std::optional<UnitId> attacker, std::string_view weapon) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return 6;
    int need = 6;
    const auto fold = [&](const RecordDeadlyDemise& d, Side owner) {
        int add = 0;
        for (const RecordFightOnDeathModifier& m : d.modifiers) {
            if (unit_matches(state, m.unit_if, owner, unit)) add += m.add;
        }
        need = std::min(need, std::max(2, d.on - add));
    };
    // Its own (Unstable Payload): a passive block of the destroyed model's records, with no "weapons".
    for_each_owned_block_in<RecordDeadlyDemise>(state, *ar, unit, &model, [&](std::uint32_t, Side owner, const RecordBlock& b) {
        const auto* d = std::get_if<RecordDeadlyDemise>(&b);
        if (d != nullptr && !d->automatic && d->on != 0 && d->weapons.empty() && owner == unit.side) fold(*d, owner);
    });
    // The attacker's (Armour Obliteration): an enemy model destroyed by an attack made with a weapon of those names.
    const Unit* a = attacker ? state.find_unit(*attacker) : nullptr;
    if (a == nullptr || a->side == unit.side || weapon.empty()) return need;
    WeaponProfile named;
    named.name = std::string(weapon);
    for_each_owned_block_in<RecordDeadlyDemise>(state, *ar, *a, nullptr, [&](std::uint32_t, Side owner, const RecordBlock& b) {
        const auto* d = std::get_if<RecordDeadlyDemise>(&b);
        if (d == nullptr || d->automatic || d->weapons.empty() || owner != a->side) return;
        RecordAttackFilter f;
        f.weapons = d->weapons;
        if (weapon_of(f, named)) fold(*d, owner);
    });
    return need;
}

// ---- M160 (D-166): reserves, set-up and moves ----

std::vector<RecordSetUpRule> record_set_up_permissions(const GameState& state, const Unit& unit) {
    std::vector<RecordSetUpRule> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for_each_block_in<RecordSetUpPermission>(state, *ar, unit, nullptr, [&](std::uint32_t ri, const RecordBlock& b) {
        if (const auto* x = std::get_if<RecordSetUpPermission>(&b)) out.push_back(RecordSetUpRule{ri, *x});
    });
    return out;
}

std::vector<SetUpDenial> record_set_up_denials(const GameState& state, Side side) {
    std::vector<SetUpDenial> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for (const Unit& u : state.units) {
        if (u.side == side || is_destroyed(u)) continue;
        for (const Model& m : u.models) {
            std::optional<SetUpDenial> d;
            // Read for each model (a bearer's, "within 12\\" of this model"): the largest range in force for it.
            for_each_owned_block_in<RecordDenySetUp>(state, *ar, u, &m, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
                const auto* x = std::get_if<RecordDenySetUp>(&b);
                if (x == nullptr || owner != u.side) return;
                const float range = inches_to_mm(static_cast<float>(x->within_in));
                if (!d || range > d->range_mm) d = SetUpDenial{m.id, u.id, range, ri};
            });
            if (d) out.push_back(*d);
        }
    }
    return out;
}

RecordValueEffects record_roll_effects(const GameState& state, const Unit& unit, ModifiedValue roll) {
    RecordValueEffects out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for_each_block_in<RecordModify, RecordIgnoreModifiers>(state, *ar, unit, nullptr, [&](std::uint32_t ri, const RecordBlock& b) {
        if (const auto* m = std::get_if<RecordModify>(&b); m != nullptr && m->value == roll && !m->charge_target) {
            out.modifiers.push_back(sourced(m->modifier, ri));
        } else if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
            if (std::find(ig->values.begin(), ig->values.end(), roll) != ig->values.end()) out.ignore.detrimental = true;
        }
    });
    return out;
}

std::optional<RecordAdvanceInstead> record_advance_instead(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<RecordAdvanceInstead> out;
    for_each_block_in<RecordAdvance>(state, *ar, unit, nullptr, [&](std::uint32_t ri, const RecordBlock& b) {
        const auto* x = std::get_if<RecordAdvance>(&b);
        if (x == nullptr || x->instead == 0) return;
        if (!out || x->instead > out->inches) out = RecordAdvanceInstead{x->instead, ri};
    });
    return out;
}

std::optional<std::uint32_t> record_advance_forbidden(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<std::uint32_t> out;
    for_each_owned_block_in<RecordAdvance>(state, *ar, unit, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        const auto* x = std::get_if<RecordAdvance>(&b);
        if (x != nullptr && x->forbidden && owner != unit.side && !out) out = ri;  // an enemy unit's aura
    });
    return out;
}

bool RecordMovePass::passes_model(const Unit& other, const Model& o) const {
    return std::any_of(models.begin(), models.end(), [&](const RecordUnitFilter& f) { return model_matches(f, other, o); });
}

bool RecordMovePass::passes_feature(const TerrainFeature& f) const {
    if (all_terrain || taller_roll) return true;
    return height_mm > 0.0f && (!f.height_mm || !more_than(*f.height_mm, height_mm));
}

bool RecordMovePass::taller(const TerrainFeature& f) const {
    return !all_terrain && taller_roll && f.height_mm && more_than(*f.height_mm, height_mm);
}

RecordMovePass record_move_pass(const GameState& state, const Unit& unit, const Model& model, MoveType type) {
    RecordMovePass out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for_each_block_in<RecordMoveThrough>(state, *ar, unit, &model, [&](std::uint32_t ri, const RecordBlock& b) {
        const auto* x = std::get_if<RecordMoveThrough>(&b);
        if (x == nullptr || std::find(x->moves.begin(), x->moves.end(), type) == x->moves.end()) return;
        if (!out.record) out.record = ri;
        if (x->models) out.models.push_back(*x->models);
        if (x->terrain == RecordTerrainPass::All) out.all_terrain = true;
        if (x->terrain == RecordTerrainPass::UpTo) {
            out.height_mm = std::max(out.height_mm, inches_to_mm(static_cast<float>(x->height_at_most)));
            out.taller_roll = out.taller_roll || x->taller_roll;
        }
        out.desperate_escape_passed = out.desperate_escape_passed || x->desperate_escape_passed;
    });
    return out;
}

std::vector<RecordSurgeRule> record_surges(const GameState& state, const Unit& unit) {
    std::vector<RecordSurgeRule> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for_each_effect_in<RecordSurge>(state, *ar, unit, nullptr,
                    [&](std::uint32_t ri, std::uint32_t ei, const RecordEffect& e, std::optional<std::uint32_t> chosen, Side) {
                        for (std::uint32_t bi = 0; bi < e.blocks.size(); ++bi) {
                            const auto* x = std::get_if<RecordSurge>(&e.blocks[bi]);
                            if (x == nullptr || !block_holds(e, bi, chosen)) continue;
                            const RuleBlockRef ref{ri, ei, bi};
                            if (std::none_of(out.begin(), out.end(), [&](const RecordSurgeRule& r) { return r.ref == ref; })) {
                                out.push_back(RecordSurgeRule{ref, *x});
                            }
                        }
                    });
    return out;
}

bool record_surges_in_play(const GameState& state) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    for (const RecordAttachment& a : ar->attachments) {
        for (const RecordEffect& e : ar->records.at(a.record).effects) {
            for (const RecordBlock& b : e.blocks) {
                if (std::holds_alternative<RecordSurge>(b)) return true;
            }
        }
    }
    return false;
}

FightMoveDistance record_fight_move_distance(const GameState& state, const Unit& unit, MoveType type) {
    FightMoveDistance out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    // M181 (D-198, F1): a random distance set ("up to D3+3\"": DEVOUT PUSH), the first in force.
    const auto random = [&out](const std::optional<DiceExpr>& d, std::uint32_t ri) {
        if (d && !out.roll) {
            out.roll = d;
            out.roll_record = ri;
        }
    };
    for_each_block_in<RecordPileIn, RecordConsolidation>(state, *ar, unit, nullptr, [&](std::uint32_t ri, const RecordBlock& b) {
        if (type == MoveType::PileIn) {
            if (const auto* x = std::get_if<RecordPileIn>(&b)) {
                out.base_in = std::max(out.base_in, x->set);
                out.add_in += x->add;
                random(x->set_dice, ri);
            }
        } else if (const auto* c = std::get_if<RecordConsolidation>(&b)) {
            out.base_in = std::max(out.base_in, c->set);
            (c->end_engaged ? out.engaged_add_in : out.add_in) += c->add;
            random(c->set_dice, ri);
        }
    });
    return out;
}

RecordFallBackForce record_enemy_fall_back(const GameState& state, const Unit& unit) {
    RecordFallBackForce out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    std::vector<std::uint32_t> counted;  // own decision: a record's modifiers once, however many units hold it
    for (const UnitId id : engaged_enemy_units(state, unit)) {
        const Unit* e = state.find_unit(id);
        if (e == nullptr) continue;
        for_each_owned_block_in<RecordEnemyFallBack>(state, *ar, *e, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
            const auto* x = std::get_if<RecordEnemyFallBack>(&b);
            if (x == nullptr || owner == unit.side || !unit_matches(state, x->units, owner, unit)) return;
            if (!out.record) out.record = ri;
            if (std::find(counted.begin(), counted.end(), ri) != counted.end()) return;
            counted.push_back(ri);
            for (const RecordFightOnDeathModifier& h : x->hazard) {
                if (h.unit_if == RecordUnitFilter{} || unit_matches(state, h.unit_if, owner, unit)) out.hazard_modifier += h.add;
            }
        });
    }
    return out;
}

int desperate_escape_dice(const GameState& state, const Unit& unit) {
    if (!records_in_play(state)) return static_cast<int>(unit.models.size());
    // M168b (D-175): Fortification: only the models the unit's move declared will move over enemy models take tests.
    const bool spared = fortification_spares_tests(state, unit);
    const std::vector<ModelId>* crossing =
        spared && state.flow.move && state.flow.move->unit == unit.id ? &state.flow.move->crossing : nullptr;
    if (spared && crossing == nullptr) return 0;
    int n = 0;
    for (const Model& m : unit.models) {
        if (crossing != nullptr && std::find(crossing->begin(), crossing->end(), m.id) == crossing->end()) continue;
        if (!record_move_pass(state, unit, m, MoveType::FallBack).desperate_escape_passed) ++n;
    }
    return n;
}

int desperate_escape_modifier(const GameState& state, const Unit& unit) {
    if (!records_in_play(state)) return 0;
    return record_enemy_fall_back(state, unit).hazard_modifier;
}

int advance_roll_total(const GameState& state, const Unit& unit) {
    const int roll = unit.phase_flags.advance_roll.value();
    if (rules_of(state) == nullptr) return roll;
    const RecordValueEffects e = record_roll_effects(state, unit, ModifiedValue::AdvanceRoll);
    if (e.modifiers.empty()) return roll;
    const RollModifiers m = roll_modifiers(ModifiedValue::AdvanceRoll, e.modifiers, e.ignore);
    return modified_roll(ModifiedValue::AdvanceRoll, roll, m.applied_net(ModifiedValue::AdvanceRoll));
}

// ---- M168b (D-175): the long tail ----

std::vector<MarkerRemovalRule> record_marker_removals(const GameState& state, Side side) {
    std::vector<MarkerRemovalRule> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for (std::uint32_t ri = 0; ri < ar->records.size(); ++ri) {
        const bool attached = std::any_of(ar->attachments.begin(), ar->attachments.end(),
                                          [ri, side](const RecordAttachment& a) { return a.record == ri && a.side == side; });
        if (!attached || ar->records[ri].stratagem) continue;
        for (const RecordEffect& e : ar->records[ri].effects) {
            if (e.trigger) continue;
            for (const RecordBlock& b : e.blocks) {
                if (const auto* m = std::get_if<RecordMarkerRemoval>(&b)) {
                    out.push_back(MarkerRemovalRule{ri, m->name, m->within_in, m->not_keywords, m->end_of_phase});
                }
            }
        }
    }
    return out;
}

std::vector<SetBackUpRule> record_set_back_ups(const GameState& state, const Unit& unit, const Model& model) {
    std::vector<SetBackUpRule> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for_each_effect_in<RecordSetBackUp>(state, *ar, unit, &model,
                    [&](std::uint32_t ri, std::uint32_t ei, const RecordEffect& e, std::optional<std::uint32_t>, Side owner) {
                        if (owner != unit.side) return;
                        for (const RecordBlock& b : e.blocks) {
                            if (const auto* x = std::get_if<RecordSetBackUp>(&b)) {
                                out.push_back(SetBackUpRule{ri, ei, x->on, e.limit, x->wounds, x->wounds_dice});
                            }
                        }
                    });
    return out;
}

std::optional<DatasheetSwitch> record_datasheet_switch(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<DatasheetSwitch> out;
    for_each_block_in<RecordUseDatasheet>(state, *ar, unit, nullptr, [&](std::uint32_t ri, const RecordBlock& b) {
        const auto* x = std::get_if<RecordUseDatasheet>(&b);
        if (x == nullptr || out) return;
        const bool any = std::any_of(unit.models.begin(), unit.models.end(), [x](const Model& m) {
            return std::any_of(x->unless_types.begin(), x->unless_types.end(),
                               [&m](const std::string& t) { return iequals(t, m.type_name); });
        });
        if (!any) out = DatasheetSwitch{ri, x->datasheet};
    });
    return out;
}

std::optional<RecordCloseQuarters> record_close_quarters(const GameState& state, const Unit& unit, const Model& model) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<RecordCloseQuarters> out;
    for_each_block_in<RecordCloseQuarters>(state, *ar, unit, &model, [&](std::uint32_t, const RecordBlock& b) {
        const auto* x = std::get_if<RecordCloseQuarters>(&b);
        if (x == nullptr) return;
        if (!out) out = RecordCloseQuarters{};
        out->weapons.insert(out->weapons.end(), x->weapons.begin(), x->weapons.end());
        out->no_hit_penalty = out->no_hit_penalty || x->no_hit_penalty;
        // M203 (D-233, AT4): every ranged weapon, the weapons of some abilities, the attacks that keep the penalty.
        out->every_ranged = out->every_ranged || x->every_ranged;
        out->abilities.insert(out->abilities.end(), x->abilities.begin(), x->abilities.end());
        out->penalty_kept.insert(out->penalty_kept.end(), x->penalty_kept.begin(), x->penalty_kept.end());
    });
    return out;
}

bool record_close_quarters_allows(const GameState& state, const Unit& unit, const Model& model,
                                  const WeaponProfile& profile, const Unit& target) {
    const std::optional<RecordCloseQuarters> cq = record_close_quarters(state, unit, model);
    if (!cq) return false;
    RecordAttackFilter named;
    named.weapons = cq->weapons;
    // M203 (D-233, AT4): every ranged weapon, or one with an ability of `abilities` of its own; a block of names alone
    // as before.
    const bool by_ability = std::any_of(cq->abilities.begin(), cq->abilities.end(),
                                        [&profile](const WeaponAbility& a) { return has_ability_of_kind(profile, a); });
    // M209 (D-239, F1): a block of the penalty alone names no weapon, so it lets none shoot.
    const bool named_weapon = !cq->weapons.empty() && weapon_of(named, profile);
    if (!(cq->every_ranged && profile.kind == WeaponKind::Ranged) && !by_ability && !named_weapon) return false;
    // "provided no other friendly units are also within Engagement Range of that enemy unit"
    for (const UnitId other : engaged_enemy_units(state, target)) {
        if (other == unit.id) continue;
        const Unit* o = state.find_unit(other);
        if (o != nullptr && o->side == unit.side) return false;
    }
    return true;
}

std::optional<RecordSurgeOptions> record_surge_options(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<RecordSurgeOptions> out;
    for_each_block_in<RecordSurgeOptions>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        const auto* x = std::get_if<RecordSurgeOptions>(&b);
        if (x == nullptr) return;
        if (!out) out = RecordSurgeOptions{};
        out->reroll = out->reroll || x->reroll;
        out->objective = out->objective || x->objective;
        out->objective_instead = out->objective_instead || x->objective_instead;  // M174b (D-189, MV1)
    });
    return out;
}

std::optional<RecordArrivalDisembark> record_arrival_disembark(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<RecordArrivalDisembark> out;
    for_each_block_in<RecordArrivalDisembark>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        if (const auto* x = std::get_if<RecordArrivalDisembark>(&b); x != nullptr && !out) out = *x;
    });
    return out;
}

bool record_starts_in_reserves(const ArmyRulesState& rules, UnitId unit) {
    for (const RecordAttachment& a : rules.attachments) {
        if (a.unit != unit || a.record >= rules.records.size()) continue;
        for (const RecordEffect& e : rules.records[a.record].effects) {
            if (e.trigger) continue;
            for (const RecordBlock& b : e.blocks) {
                if (std::holds_alternative<RecordStartInReserves>(b)) return true;
            }
        }
    }
    return false;
}

bool has_hand_written_block(const GameState& state, const Unit& unit, std::string_view name) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool found = false;
    for_each_block_in<RecordHandWritten>(state, *ar, unit, nullptr, [&](std::uint32_t, const RecordBlock& b) {
        found = found || hand_written_block(b, name) != nullptr;
    });
    return found;
}

std::optional<std::uint32_t> hand_written_record(const GameState& state, const Unit& unit, std::string_view name) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<std::uint32_t> found;
    for_each_block_in<RecordHandWritten>(state, *ar, unit, nullptr, [&](std::uint32_t ri, const RecordBlock& b) {
        if (!found && hand_written_block(b, name) != nullptr) found = ri;
    });
    return found;
}

bool record_lone_operative_lost(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    const auto lone = [](const RecordBlock& b) {
        const auto* x = std::get_if<RecordLoseRule>(&b);
        return x != nullptr && x->rule == "Lone Operative";
    };
    bool lost = false;
    const auto pre = [&lone](const RecordEffect& e, const BlockKinds&) {
        return e.trigger && std::any_of(e.blocks.begin(), e.blocks.end(), lone);
    };
    for_each_effect_of(state, *ar, unit, nullptr, pre,
                       [&](std::uint32_t, std::uint32_t, const RecordEffect& e, std::optional<std::uint32_t> chosen, Side) {
                           for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
                               lost = lost || (lone(e.blocks[bi]) && block_holds(e, bi, chosen));
                           }
                       });
    return lost;
}

bool fortification_engaged_only(const GameState& state, const Unit& unit) {
    if (rules_of(state) == nullptr || is_destroyed(unit)) return false;
    const std::vector<UnitId> engaged = engaged_enemy_units(state, unit);
    if (engaged.empty()) return false;
    return std::all_of(engaged.begin(), engaged.end(), [&state](UnitId id) {
        const Unit* other = state.find_unit(id);
        return other != nullptr && has_keyword(*other, "FORTIFICATION") && has_hand_written_block(state, *other, kFortification);
    });
}

bool engagement_lifted(const GameState& state, const Unit& unit, bool fortifications) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr || is_destroyed(unit)) return false;
    const std::vector<UnitId> engaged = engaged_enemy_units(state, unit);
    if (engaged.empty()) return false;
    return std::all_of(engaged.begin(), engaged.end(), [&](UnitId id) {
        const Unit* other = state.find_unit(id);
        if (other == nullptr) return false;
        if (fortifications && has_keyword(*other, "FORTIFICATION") && has_hand_written_block(state, *other, kFortification)) {
            return true;
        }
        bool lifted = false;
        for_each_block_in<RecordTargetsUnengaged>(state, *ar, *other, nullptr, [&lifted](std::uint32_t, const RecordBlock& b) {
            lifted = lifted || std::holds_alternative<RecordTargetsUnengaged>(b);
        });
        return lifted;
    });
}

namespace {

// The place_marker step with "replaces" of a record's effect, if any.
const RecordPlaceMarker* replacing_marker(const RecordEffect& e) {
    for (const RecordStep& st : e.steps) {
        if (const auto* p = std::get_if<RecordPlaceMarker>(&st); p != nullptr && p->replaces) return p;
    }
    return nullptr;
}

// Each effect of `unit`'s own rules (a model that holds the rule left) with such a step, until `found` returns true.
template <typename Found>
bool any_replacing_marker(const ArmyRulesState& ar, const Unit& unit, Found found) {
    for (const RecordAttachment& a : ar.attachments) {
        if (a.side != unit.side || a.unit != std::optional<UnitId>(unit.id)) continue;
        for (const RecordEffect& e : ar.records[a.record].effects) {
            const RecordPlaceMarker* p = replacing_marker(e);
            if (p == nullptr) continue;
            const bool held = a.models.empty() || std::any_of(a.models.begin(), a.models.end(), [&unit](ModelId id) {
                return find_model(unit, id) != nullptr;
            });
            if (held && found(a, e, *p)) return true;
        }
    }
    return false;
}

}  // namespace

bool own_shooting_phase(const GameState& state, const Unit& unit) {
    const Side turn = state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);  // 07.02
    return state.flow.stage == Stage::Shoot && unit.side == turn &&
           !(state.flow.rule_shooter && state.flow.rule_shooter->unit == unit.id);
}

const RuleMarker* target_marker(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr || state.markers.empty()) return nullptr;
    const RuleMarker* out = nullptr;
    (void)any_replacing_marker(*ar, unit, [&](const RecordAttachment&, const RecordEffect&, const RecordPlaceMarker& p) {
        for (const RuleMarker& m : state.markers) {
            if (m.side == unit.side && m.unit == std::optional<UnitId>(unit.id) && m.name == p.name) out = &m;
        }
        return out != nullptr;
    });
    return out;
}

bool has_target_marker_rule(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    return ar != nullptr && any_replacing_marker(*ar, unit, [](const RecordAttachment&, const RecordEffect&,
                                                               const RecordPlaceMarker&) { return true; });
}

bool places_target_marker(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr || is_destroyed(unit)) return false;
    return any_replacing_marker(*ar, unit, [&](const RecordAttachment& a, const RecordEffect& e, const RecordPlaceMarker&) {
        if (!e.trigger) return false;
        const RecordOn& o = *e.trigger;
        if (std::find(o.on.begin(), o.on.end(), RecordTrigger::SelectedToShoot) == o.on.end()) return false;
        // "In your Shooting phase, each time this model is selected to shoot, if it has not shot with its Deathstrike
        // missile this battle".
        if (!own_shooting_phase(state, unit)) return false;
        return !o.unit_if || record_unit_matches(state, *o.unit_if, a.side, unit);
    });
}

bool fortification_spares_tests(const GameState& state, const Unit& unit) {
    return unit.battle_shocked && fortification_engaged_only(state, unit);
}

std::vector<std::string> overridden_rules(const GameState& state, const Unit& unit) {
    std::vector<std::string> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (x.record >= ar->records.size() || x.effect >= ar->records[x.record].effects.size()) continue;
        const RecordEffect& e = ar->records[x.record].effects[x.effect];
        if (e.overrides.empty() || x.unit != std::optional<UnitId>(unit.id)) continue;
        out.push_back(e.overrides);
    }
    return out;
}


// ---- M173 (D-180): Combat Doctrines ----

std::vector<DoctrineRef> side_doctrines(const ArmyRulesState& rules, Side side) {
    std::vector<DoctrineRef> out;
    for (std::uint32_t ri = 0; ri < rules.records.size(); ++ri) {
        const RuleRecord& r = rules.records[ri];
        if (!r.doctrines || r.stratagem) continue;
        const bool attached = std::any_of(rules.attachments.begin(), rules.attachments.end(), [ri, side](const RecordAttachment& a) {
            return a.record == ri && a.side == side;
        });
        if (!attached) continue;
        for (std::uint32_t ei = 0; ei < r.effects.size(); ++ei) {
            const std::string& n = r.effects[ei].doctrine;
            if (n.empty() || std::any_of(out.begin(), out.end(), [&n](const DoctrineRef& d) { return d.name == n; })) continue;
            out.push_back(DoctrineRef{ri, ei, n});
        }
    }
    return out;
}

std::optional<DoctrineRef> find_doctrine(const ArmyRulesState& rules, Side side, std::string_view name) {
    for (DoctrineRef& d : side_doctrines(rules, side)) {
        if (d.name == name) return std::move(d);
    }
    return std::nullopt;
}

std::vector<std::string> active_doctrines(const GameState& state, const Unit& unit) {
    std::vector<std::string> out;
    if (!state.army_rules || !doctrines_in_play(*state.army_rules)) return out;
    const ArmyRulesState& ar = *state.army_rules;
    const DoctrineParts parts = doctrine_parts(state, ar, unit);
    const auto add = [&](const std::string& n) {
        if (!listed(parts.never, n) && !listed(out, n)) out.push_back(n);
    };
    for (const ActiveRuleEffect& x : state.rule_effects) {
        const std::string* d = entry_doctrine(ar, x);
        if (d != nullptr && x.unit == std::optional<UnitId>(unit.id) && x.side == unit.side) add(*d);
    }
    for (const std::string& n : parts.active) add(n);
    return out;
}

bool doctrine_active(const GameState& state, const Unit& unit, std::string_view name) {
    return state.army_rules && doctrines_in_play(*state.army_rules) && doctrine_active_for(state, unit, std::string(name));
}

bool doctrine_never(const GameState& state, const Unit& unit, std::string_view name) {
    if (!state.army_rules || !doctrines_in_play(*state.army_rules)) return false;
    const DoctrineParts parts = doctrine_parts(state, *state.army_rules, unit);
    return std::find(parts.never.begin(), parts.never.end(), name) != parts.never.end();
}

namespace {

// CD2: a doctrine's selections are its side's once-per-battle uses of its definition (D-180: RuleUse with no unit and no
// option, kept for the battle).
int selections_of(const GameState& state, Side side, const DoctrineRef& d) {
    return static_cast<int>(std::count_if(state.rule_uses.begin(), state.rule_uses.end(), [&](const RuleUse& u) {
        return u.record == d.record && u.effect == d.effect && u.side == side && !u.unit && !u.option &&
               u.limit == RuleLimit::OncePerBattle;
    }));
}

// The extra selections `side`'s rules allow now: each "doctrine_extra" block once (its doctrines: one of them with
// "one_of", else one item for each), from a passive effect of a rule of the side that holds (an army's, or a unit's
// still in the army: not destroyed), its "while" read as "army_includes".
std::vector<std::vector<std::string>> doctrine_extras(const GameState& state, Side side) {
    std::vector<std::vector<std::string>> out;
    const ArmyRulesState& ar = *state.army_rules;
    std::vector<RuleBlockRef> seen;
    for (const RecordAttachment& a : ar.attachments) {
        if (a.side != side || a.record >= ar.records.size() || !ar.records[a.record].doctrines) continue;
        if (a.unit) {
            const Unit* u = find_unit_anywhere(state, *a.unit);
            // Its source models still in the unit (as own_effect_holds): a leader's rule ends with the leader.
            if (u == nullptr || is_destroyed(*u) || !any_source_in(*u, a)) continue;
        }
        const RuleRecord& r = ar.records[a.record];
        for (std::uint32_t ei = 0; ei < r.effects.size(); ++ei) {
            const RecordEffect& e = r.effects[ei];
            if (e.trigger || e.when != RecordWhen::Always || !e.doctrine.empty()) continue;
            const bool extra = std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
                const auto* d = std::get_if<RecordDoctrine>(&b);
                return d != nullptr && !d->extra.empty();
            });
            if (!extra) continue;
            // Its "while" is at most "army_includes" (check_doctrine_parts).
            if (e.while_unit && !e.while_unit->army_includes.empty() &&
                !army_includes_holds(state, side, e.while_unit->army_includes.front())) {
                continue;
            }
            for (std::uint32_t bi = 0; bi < e.blocks.size(); ++bi) {
                const auto* d = std::get_if<RecordDoctrine>(&e.blocks[bi]);
                const RuleBlockRef ref{a.record, ei, bi};
                if (d == nullptr || d->extra.empty() || listed(seen, ref)) continue;
                seen.push_back(ref);
                if (d->one_of) {
                    out.push_back(d->extra);
                } else {
                    for (const std::string& n : d->extra) out.push_back({n});
                }
            }
        }
    }
    return out;
}

// Each selection beyond a doctrine's first is one extra of a distinct item naming it (a matching, by backtracking).
bool extras_cover(const std::vector<std::string>& over, std::size_t k, const std::vector<std::vector<std::string>>& items,
                  std::vector<bool>& used) {
    if (k == over.size()) return true;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (used[i] || std::find(items[i].begin(), items[i].end(), over[k]) == items[i].end()) continue;
        used[i] = true;
        if (extras_cover(over, k + 1, items, used)) return true;
        used[i] = false;
    }
    return false;
}

}  // namespace

int doctrine_selections(const GameState& state, Side side, std::string_view name) {
    if (!state.army_rules) return 0;
    const std::optional<DoctrineRef> d = find_doctrine(*state.army_rules, side, name);
    return d ? selections_of(state, side, *d) : 0;
}

bool doctrine_selectable(const GameState& state, Side side, std::string_view name) {
    if (!state.army_rules) return false;
    const std::vector<DoctrineRef> all = side_doctrines(*state.army_rules, side);
    std::vector<std::string> over;
    bool again = false;
    for (const DoctrineRef& d : all) {
        const int n = selections_of(state, side, d);
        for (int k = 1; k < n; ++k) over.push_back(d.name);
        if (d.name == name && n > 0) {
            over.push_back(d.name);  // this selection's
            again = true;
        }
    }
    if (!again) return true;
    const std::vector<std::vector<std::string>> items = doctrine_extras(state, side);
    if (over.size() > items.size()) return false;
    std::vector<bool> used(items.size(), false);
    return extras_cover(over, 0, items, used);
}

bool army_includes(const GameState& state, Side side, const RecordUnitFilter& filter) {
    return army_includes_holds(state, side, filter);
}

// ---- M203 (D-233) ----

bool record_close_quarters_penalty_kept(const RecordCloseQuarters& cq, const WeaponProfile& profile) {
    return std::any_of(cq.penalty_kept.begin(), cq.penalty_kept.end(),
                       [&profile](const WeaponAbility& a) { return has_ability_of_kind(profile, a); });
}

std::optional<OnlyTargets> record_only_targets(const GameState& state, const Unit& unit, WeaponKind kind) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return std::nullopt;
    std::optional<OnlyTargets> out;
    for_each_owned_block_in<RecordOnlyTarget>(state, *ar, unit, nullptr, [&](std::uint32_t ri, Side owner, const RecordBlock& b) {
        const auto* x = std::get_if<RecordOnlyTarget>(&b);
        if (x == nullptr || (x->type && *x->type != kind)) return;
        OnlyTargets t;
        t.record = ri;
        t.if_eligible = x->if_eligible;
        for (const Unit& u : state.units) {
            if (!is_destroyed(u) && in_selection(state, owner, x->selected, u.id)) t.units.push_back(u.id);
        }
        // Two blocks: the units of both (own decision: none so far).
        if (out) {
            std::erase_if(out->units, [&t](UnitId id) { return std::find(t.units.begin(), t.units.end(), id) == t.units.end(); });
            out->if_eligible = out->if_eligible && t.if_eligible;
        } else {
            out = std::move(t);
        }
    });
    return out;
}

std::vector<std::pair<std::uint32_t, RecordScreen>> record_screens(const GameState& state, const Unit& unit) {
    std::vector<std::pair<std::uint32_t, RecordScreen>> out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr || !any_record(state, &RuleRecord::has_screen)) return out;
    for_each_block_in<RecordScreen>(state, *ar, unit, nullptr, [&out](std::uint32_t ri, const RecordBlock& b) {
        if (const auto* x = std::get_if<RecordScreen>(&b)) out.emplace_back(ri, *x);
    });
    return out;
}

bool record_shocked_target(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool out = false;
    for_each_block_in<RecordShockedTarget>(state, *ar, unit, nullptr, [&out](std::uint32_t, const RecordBlock& b) {
        out = out || std::holds_alternative<RecordShockedTarget>(b);
    });
    return out;
}

// ---- M202 (D-232): Orders ----

std::vector<OrderBlockRef> order_blocks(const GameState& state, const Unit& unit, const Model* model) {
    std::vector<OrderBlockRef> out;
    if (!state.army_rules || !orders_in_play(*state.army_rules)) return out;
    for_each_effect_in<RecordOrders>(state, *state.army_rules, unit, model,
                       [&](std::uint32_t ri, std::uint32_t ei, const RecordEffect& e, std::optional<std::uint32_t> chosen,
                           Side owner) {
                           if (owner != unit.side) return;
                           for (std::uint32_t bi = 0; bi < e.blocks.size(); ++bi) {
                               const auto* o = std::get_if<RecordOrders>(&e.blocks[bi]);
                               if (o != nullptr && block_holds(e, bi, chosen)) out.push_back({{ri, ei, bi}, o});
                           }
                       });
    return out;
}

}  // namespace wh40k::core
