// M148 (D-150): the records' triggered rules. A trigger (the start or end of a phase, turn or battle round, a unit
// selected to shoot or fight, a unit that has shot, a unit destroyed, an attack allocated, another rule used) finds the
// records' triggered effects it triggers; they are queued in 01.03.02's order (app): the active player's mandatory ones,
// then a window of their optional ones (D-096's UseStratagems with the stratagems of that moment, answered by UseRule or
// DeclineStratagems), then the opposing player's. The queue's head is resolved once no attack is in progress (05.04.04):
// a rule's steps in order (a selection, a choice, a test, mortal wounds, a roll, CP), each a decision of its player's
// or a roll (D-095), and its blocks persist in GameState::rule_effects for its duration (app 01.02.02). Without a record
// in play nothing here runs: every trigger site falls back to what it did before.

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/state/objectives.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/geometry/within_range.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/aircraft.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/modifier_pipeline.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/surging.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

// M149 (D-151), M158 (D-164): the core abilities the `ended` entries granted (a "selected" effect's to its selected
// units), removed unless an entry of the same record still holds for the unit (defined with end_rule_effects).
void strip_ended_grants(GameState& state, const std::vector<ActiveRuleEffect>& ended);

namespace {

template <typename T>
bool contains(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

// M167 (D-173, G5): a profile of one of `names` (its name or its stem before " - ", case ignored: as
// record_effects.cpp's weapon_of).
bool profile_named(std::string_view profile, const std::vector<std::string>& names) {
    const auto same = [](std::string_view a, std::string_view b) {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
                   return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
               });
    };
    const std::size_t dash = profile.find(" - ");
    const std::string_view stem = dash == std::string_view::npos ? profile : profile.substr(0, dash);
    return std::any_of(names.begin(), names.end(),
                       [&](const std::string& n) { return same(n, profile) || same(n, stem); });
}

const RecordEffect& effect_of(const GameState& state, const TriggeredRule& r) {
    return state.army_rules->records.at(r.record).effects.at(r.effect);
}

bool on_battlefield(const GameState& state, UnitId id) {
    const Unit* u = state.find_unit(id);
    return u != nullptr && !is_destroyed(*u);
}

// M174b (D-189): the unit is embarked within a TRANSPORT that is on the battlefield.
bool embarked_on_battlefield(const GameState& state, UnitId id) {
    const EmbarkedUnit* in = find_embarked(state, id);
    return in != nullptr && !in->unit.models.empty() && on_battlefield(state, in->transport);
}

// M202 (D-232, OR3): an OFFICER embarked within a TRANSPORT on the battlefield hears its rule that issues Orders while it
// can issue some there (an "embarked" range: VOX-RELAY's, or its TRANSPORT's Mobile Command Vehicle).
// An uncounted step ("one additional Order") needs no Orders left, only an OFFICER that can issue Orders there.
bool embarked_officer(const GameState& state, const RecordEffect& e, UnitId id) {
    bool issues = false;
    bool uncounted = false;
    for (const RecordStep& st : e.steps) {
        const auto* io = std::get_if<RecordIssueOrder>(&st);
        if (io == nullptr || io->by_unit) continue;
        issues = true;
        uncounted = uncounted || io->uncounted;
    }
    if (!issues || !embarked_on_battlefield(state, id)) return false;
    const Unit& u = find_embarked(state, id)->unit;
    return std::any_of(u.models.begin(), u.models.end(), [&](const Model& m) {
        return uncounted ? can_issue_orders(state, u, m) : orders_left(state, u, m) > 0;
    });
}

bool phase_matches(RecordPhase p, Stage stage) {
    switch (p) {
        case RecordPhase::Any: return true;
        case RecordPhase::Command: return phase_of(stage) == Phase::Command;
        case RecordPhase::Movement: return phase_of(stage) == Phase::Movement;
        case RecordPhase::Shooting: return phase_of(stage) == Phase::Shooting;
        case RecordPhase::Charge: return phase_of(stage) == Phase::Charge;
        case RecordPhase::Fight: return phase_of(stage) == Phase::Fight;
    }
    return false;
}

bool player_matches(RecordPlayer p, Side side, Side turn) {
    switch (p) {
        case RecordPlayer::Any: return true;
        case RecordPlayer::Self: return side == turn;
        case RecordPlayer::Opponent: return side != turn;
    }
    return false;
}

bool is_unit_trigger(RecordTrigger k) {
    return k == RecordTrigger::SelectedToShoot || k == RecordTrigger::SelectedToFight || k == RecordTrigger::HasShot ||
           k == RecordTrigger::RuleUsed || k == RecordTrigger::AttackAllocated ||
           // M159 (D-165): the unit that has fought, destroyed, lost a model or is targeted.
           k == RecordTrigger::HasFought || k == RecordTrigger::DestroysUnit || k == RecordTrigger::DestroysModel ||
           k == RecordTrigger::ModelDestroyed || k == RecordTrigger::Targeted ||
           k == RecordTrigger::TargetsSelected;  // M209 (D-239, F2): a rule of the attacking unit's own
}

// M159 (D-165): the triggers about the rule's own unit (an army's rule: any of its units), or about an enemy unit where
// their "units" are enemy units, measured from the rule's models.
bool is_either_trigger(RecordTrigger k) {
    return k == RecordTrigger::SetUp || k == RecordTrigger::SelectedToMove || k == RecordTrigger::TestTaken ||
           k == RecordTrigger::DeclaresCharge || k == RecordTrigger::EndsChargeMove ||
           k == RecordTrigger::SelectsChargeTargets;  // M174 (D-187, TG1)
}

bool measures(const RecordUnitFilter& f) {
    return f.within_in > 0 || f.visible || f.engaged || f.wholly_within_in > 0 || f.disembarked_from;  // D-233
}

// M159 (D-165): a filter's distance parts ("within_in", "visible", "engaged") measured from `from`'s models (`models`
// only, where given) to `to`; with `last`, to that model (a destroyed unit's last model, 05.04.06: never visible or
// engaged).
bool measured_from(const GameState& state, const RecordUnitFilter& f, const Unit& from, const std::vector<ModelId>& models,
                   const Unit& to, const Model* last) {
    const auto mine = [&models](const Model& m) { return models.empty() || contains(models, m.id); };
    if (f.within_in > 0) {
        const float range = inches_to_mm(static_cast<float>(f.within_in));
        const bool near = std::any_of(from.models.begin(), from.models.end(), [&](const Model& m) {
            if (!mine(m)) return false;
            if (last != nullptr) return bases_within(pose_of(m), pose_of(*last), range);
            const std::optional<float> d = model_distance_to_unit(pose_of(m), to);
            return d && within(*d, range);
        });
        if (!near) return false;
    }
    if (f.visible && (last != nullptr || std::none_of(from.models.begin(), from.models.end(), [&](const Model& m) {
                          return mine(m) && unit_visible_to_model(state, m, to);
                      }))) {
        return false;
    }
    if (f.engaged && (last != nullptr || std::none_of(from.models.begin(), from.models.end(), [&](const Model& m) {
                          return mine(m) && std::any_of(to.models.begin(), to.models.end(), [&](const Model& n) {
                                     return models_engaged(posed_of(m), posed_of(n));
                                 });
                      }))) {
        return false;
    }
    // M203 (D-233, CN4): wholly within N" of the measured models (D-009: every model of `to` wholly within that distance
    // of one of them; never a destroyed unit's last model, own decision), and disembarked this turn from `from`.
    if (f.wholly_within_in > 0) {
        const float range = inches_to_mm(static_cast<float>(f.wholly_within_in));
        if (last != nullptr || to.models.empty() || !std::all_of(to.models.begin(), to.models.end(), [&](const Model& n) {
                return std::any_of(from.models.begin(), from.models.end(), [&](const Model& m) {
                    return mine(m) && wholly_within_of(pose_of(n), pose_of(m), range);
                });
            })) {
            return false;
        }
    }
    return !f.disembarked_from || to.turn_flags.disembarked_from == from.id;
}

// M159 (D-165): a unit trigger's own facts: the attacks' victims ("destroyed"), the victim, the attacker ("by"), the
// used rule's test ("passed"); and the unit it is about.
bool unit_trigger_holds(const GameState& state, const RecordAttachment& a, const RecordOn& o, const Trigger& t,
                        const Unit& u, TriggeredRule& r) {
    if (o.destroyed_units || o.destroyed_models) {
        // M179 (D-196, F3): a destroyed unit within N" of the rule's unit: one of its models those attacks destroyed,
        // where it was destroyed (own decision: the unit's last models stood there).
        const Unit* holder = o.destroyed_within_in > 0 && a.unit ? state.find_unit(*a.unit) : nullptr;
        if (o.destroyed_within_in > 0 && (holder == nullptr || is_destroyed(*holder))) return false;
        const auto near = [&](const AttackVictim& v) {
            if (holder == nullptr) return true;
            const float range = inches_to_mm(static_cast<float>(o.destroyed_within_in));
            return std::any_of(holder->models.begin(), holder->models.end(), [&](const Model& m) {
                return (a.models.empty() || contains(a.models, m.id)) &&
                       bases_within(pose_of(m), pose_of(v.model), range);
            });
        };
        const bool any = std::any_of(t.destroyed.begin(), t.destroyed.end(), [&](const AttackVictim& v) {
            const Unit* x = find_unit_anywhere(state, v.unit);
            if (x == nullptr) return false;
            if (o.destroyed_units) {
                return is_destroyed(*x) && record_unit_matches(state, *o.destroyed_units, a.side, *x) && near(v);
            }
            return record_model_matches(*o.destroyed_models, *x, v.model);
        });
        if (!any) return false;
    }
    if (t.kind == RecordTrigger::DestroysUnit || t.kind == RecordTrigger::DestroysModel) {
        const Unit* v = t.other ? find_unit_anywhere(state, *t.other) : nullptr;
        if (v == nullptr) return false;
        if (o.victim) {
            if (t.kind == RecordTrigger::DestroysUnit ? !record_unit_matches(state, *o.victim, a.side, *v)
                                                      : !t.victim || !record_model_matches(*o.victim, *v, *t.victim)) {
                return false;
            }
        }
        if (!o.weapons.empty() && !contains(o.weapons, t.weapon)) return false;  // M168 (D-174)
        r.about = v->id;
        if (t.kind == RecordTrigger::DestroysUnit) r.about_model = t.victim;  // M168 (D-174): its last model
        if (!r.models.empty() || effect_of(state, r).who == RecordWho::Models) {
            // "each time this model destroys ...": one of the rule's models made the attack (own decision: a rule's or
            // a deadly demise's mortal wounds are its unit's, not a model's)
            std::erase_if(r.models, [&t](ModelId m) { return !contains(t.shooters, m); });
            if (r.models.empty()) return false;
        }
    }
    if (t.kind == RecordTrigger::ModelDestroyed) {
        r.about = t.other;
        if (adds_models(effect_of(state, r))) r.about_model = t.victim;  // M168b (D-175): Split reads its type and place
    }
    if (t.kind == RecordTrigger::Targeted) {
        const Unit* by = t.other ? state.find_unit(*t.other) : nullptr;
        if (by == nullptr) return false;
        if (o.by && (!record_unit_matches(state, *o.by, a.side, *by) ||
                     (measures(*o.by) && !measured_from(state, *o.by, u, r.models.empty() ? a.models : r.models, *by,
                                                        nullptr)))) {
            return false;
        }
        r.about = by->id;
    }
    if (t.kind == RecordTrigger::RuleUsed && o.passed &&
        (!t.tested || t.passed != *o.passed || t.result < o.result_at_least)) {
        return false;
    }
    // M162 (D-168, T11): "gains [LETHAL HITS] as the result of a Dark Pact": the used rule's choice was that option (or
    // every option, a rider's "select both abilities").
    if (t.kind == RecordTrigger::RuleUsed && o.option != 0 &&
        (!t.option || (*t.option != kEveryOption && *t.option + 1 != o.option &&
                       !option_set_holds(*t.option, o.option - 1)))) {  // M181b (D-199, F5): or a set holding it
        return false;
    }
    return true;
}

// M159 (D-165): an either trigger's own facts.
bool either_trigger_holds(const RecordOn& o, const Trigger& t) {
    if (!o.how.empty() && (!t.how || !set_up_listed(o.how, *t.how))) return false;
    if (t.kind == RecordTrigger::SelectedToMove && !o.moves.empty() && (!t.move || !contains(o.moves, *t.move))) {
        return false;
    }
    if (o.battle_shock_tests && *o.battle_shock_tests != t.battle_shock) return false;
    return !o.passed || *o.passed == t.passed;
}

std::vector<ModelId> sources_in(const Unit& u, const std::vector<ModelId>& models) {
    std::vector<ModelId> out;
    for (const Model& m : u.models) {
        if (models.empty() || contains(models, m.id)) out.push_back(m.id);
    }
    return out;
}

// 01.03.01: the use a limited triggered rule counts as (the unit it is attached to; none: the army's).
// M150 (D-152): an ends_move trigger's unit (t.unit) ended one of the trigger's moves on the battlefield, matches its
// "units" filter for the rule's side, and (its "within_in") is within that range of one of the rule's models.
bool move_ended_near(const GameState& state, const RecordAttachment& a, const RecordOn& o, const Trigger& t,
                     const Unit* holder) {
    const Unit* moved = t.unit ? state.find_unit(*t.unit) : nullptr;
    if (moved == nullptr || is_destroyed(*moved) || holder == nullptr || !o.units) return false;
    if (o.self && moved->id != holder->id) return false;  // M164 (D-170): "after this unit ends a Normal move"
    if (!record_unit_matches(state, *o.units, a.side, *moved)) return false;
    if (!o.moves.empty() && (!t.move || !contains(o.moves, *t.move))) return false;
    // M179 (D-196, F2): "an enemy unit that was engaged with this unit ends a fall-back move".
    if (o.fell_back_from && !contains(t.left, holder->id)) return false;
    // M206 (D-236): "from": "unit": measured from every model of the rule's unit.
    const std::vector<ModelId> own = o.from_unit ? std::vector<ModelId>{} : a.models;
    // M203 (D-233, CN4; Codex on PR 204): wholly within N" of the rule's models, or disembarked from its TRANSPORT, as
    // measured_from reads them.
    if (o.units->wholly_within_in > 0 || o.units->disembarked_from) {
        RecordUnitFilter m203;
        m203.wholly_within_in = o.units->wholly_within_in;
        m203.disembarked_from = o.units->disembarked_from;
        if (!measured_from(state, m203, *holder, own, *moved, nullptr)) return false;
    }
    if (o.units->within_in == 0) return true;
    const float range = inches_to_mm(static_cast<float>(o.units->within_in));
    return std::any_of(holder->models.begin(), holder->models.end(), [&](const Model& m) {
        if (!own.empty() && !contains(own, m.id)) return false;
        const std::optional<float> d = model_distance_to_unit(pose_of(m), *moved);
        return d && within(*d, range);
    });
}

RuleUse use_of(const GameState& state, const TriggeredRule& r) {
    const RecordEffect& e = effect_of(state, r);
    // Codex on PR 121 (D-170): a limit "for the army" counts every unit's use as one (the army's).
    // M178 (D-195, F4): a limit shared with an earlier effect counts as that effect's use.
    return RuleUse{r.record, e.limit_as.value_or(r.effect), r.side,
                   r.unit && !e.limit_army ? record_use_unit(state, r.record, r.side, *r.unit) : std::optional<UnitId>{},
                   e.limit};
}

bool limit_spent(const GameState& state, const TriggeredRule& r) {
    const RecordEffect& e = effect_of(state, r);
    if (e.limit == RuleLimit::None) return false;
    const RuleUse use = use_of(state, r);
    return std::any_of(state.rule_uses.begin(), state.rule_uses.end(), [&use](const RuleUse& u) {
        return u.record == use.record && u.effect == use.effect && u.side == use.side && u.unit == use.unit && !u.option;
    });
}

// The unit a persisting entry holds for: the subject (none: every unit of the side, an army's rule).
std::optional<UnitId> entry_unit(const GameState& state, const TriggeredRule& r) {
    return effect_of(state, r).who == RecordWho::Army ? std::nullopt : r.unit;
}

ActiveRuleEffect* entry_of(GameState& state, const TriggeredRule& r) {
    const std::optional<UnitId> unit = entry_unit(state, r);
    for (ActiveRuleEffect& x : state.rule_effects) {
        if (x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit == unit) return &x;
    }
    return nullptr;
}

void write_core_grants(GameState& state, const TriggeredRule& r, const RecordEffect& e, const std::vector<UnitId>& selected,
                       std::optional<std::uint32_t> option);

// M203 (D-233, ST3): a stratagem's "steps": "once": the selection or choice its first target's steps made is kept by the
// entries of its other targets too (begun as it was used, each still without one; one use per phase, 15.01), and the
// core abilities that choice or selection grants are written for them too (as for the first target).
void share_once(GameState& state, const TriggeredRule& r, const ActiveRuleEffect& made) {
    const RecordEffect& e = effect_of(state, r);
    if (!e.steps_once) return;
    struct Shared {
        TriggeredRule rule;
        std::vector<UnitId> selected;
        std::optional<std::uint32_t> option;
    };
    std::vector<Shared> grants;
    for (ActiveRuleEffect& x : state.rule_effects) {
        if (&x == &made || x.record != r.record || x.effect != r.effect || x.side != r.side) continue;
        const bool selection = x.selected.empty() && !made.selected.empty();
        const bool option = !x.option && made.option;
        if (selection) x.selected = made.selected;
        if (option) x.option = made.option;
        if ((selection || option) && x.unit) {
            TriggeredRule other = r;
            other.unit = x.unit;
            other.models = x.models;
            grants.push_back(Shared{std::move(other), x.selected, x.option});
        }
    }
    for (const Shared& g : grants) {
        write_core_grants(state, g.rule, e, g.selected, std::nullopt);
        if (g.option) write_core_grants(state, g.rule, e, g.selected, g.option);
    }
}

bool in_force(const GameState& state, const TriggeredRule& r) {
    const std::optional<UnitId> unit = entry_unit(state, r);
    return std::any_of(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& x) {
        return x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit == unit;
    });
}

// ---- M174 (D-187) ----

// PS1: a psychic ability its unit cannot use: Librarius's limit holds for it and the levels it used this battle round
// with this one's would exceed its psyker level.
bool psychic_spent(const GameState& state, const TriggeredRule& r) {
    const RecordEffect& e = effect_of(state, r);
    if (e.psychic_level == 0 || !r.unit) return false;
    const Unit* u = state.find_unit(*r.unit);
    if (u == nullptr) return false;
    const PsykerLevel p = psyker_level(state, *u);
    return p.limited && u->psychic_levels + e.psychic_level > p.level;
}

void secure_objective(GameState& state, const RuleResolution& res, std::uint32_t i, Events& events) {
    ObjectiveArea& area = state.mission->objectives.at(i);
    area.secured_by = res.rule.side;  // 14.03
    events.push_back(event::ObjectiveSecured{i, area.name, res.rule.side, res.rule.unit.value_or(UnitId{0}), 0,
                                             record_name(state, res.rule.record)});
}

// OB1: "that objective is snared": each objective the subject is controlling (its player controls it, the unit within
// range of it: own decision) is put in the state for the effect's lifetime (an entry of its own); "end": each objective
// in that state (its side's) the trigger's unit is within range of is no longer.
// Codex on PR 141: an end step reads the objectives as the rule started (`objectives_in_state`), as its unit stood.
std::vector<std::uint32_t> objectives_in_state(const GameState& state, Side side, const Unit& u, const std::string& name) {
    std::vector<std::uint32_t> out;
    if (!state.mission || is_destroyed(u)) return out;
    for (std::uint32_t i = 0; i < state.mission->objectives.size(); ++i) {
        const ObjectiveArea& area = state.mission->objectives[i];
        const bool in_state = std::any_of(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& x) {
            return x.side == side && x.objective == std::optional<std::uint32_t>(i) && x.name == name;
        });
        if (in_state && std::any_of(u.models.begin(), u.models.end(),
                                    [&area](const Model& m) { return model_within_objective(m, area); })) {
            out.push_back(i);
        }
    }
    return out;
}

void objective_state_progress(GameState& state, const RuleResolution& res, const RecordObjectiveState& os, Events& events) {
    if (!state.mission) return;
    const RecordEffect& e = effect_of(state, res.rule);
    const std::string rule = record_name(state, res.rule.record);
    if (os.end) {
        for (const std::uint32_t i : res.state_objectives) {
            const auto in_state = [&](const ActiveRuleEffect& x) {
                return x.side == res.rule.side && x.objective == std::optional<std::uint32_t>(i) && x.name == os.name;
            };
            if (std::none_of(state.rule_effects.begin(), state.rule_effects.end(), in_state)) continue;
            std::erase_if(state.rule_effects, in_state);
            events.push_back(event::ObjectiveStateChanged{rule, res.rule.side, i, state.mission->objectives.at(i).name,
                                                          os.name, true});
        }
        return;
    }
    const Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    if (u == nullptr || is_destroyed(*u)) return;
    for (std::uint32_t i = 0; i < state.mission->objectives.size(); ++i) {
        const ObjectiveArea& area = state.mission->objectives[i];
        if (std::none_of(u->models.begin(), u->models.end(), [&area](const Model& m) { return model_within_objective(m, area); })) {
            continue;
        }
        const auto in_state = [&](const ActiveRuleEffect& x) {
            return x.side == res.rule.side && x.objective == std::optional<std::uint32_t>(i) && x.name == os.name;
        };
        const bool already = std::any_of(state.rule_effects.begin(), state.rule_effects.end(), in_state);
        if (area.controller != res.rule.side || already) continue;
        ActiveRuleEffect entry{res.rule.record, res.rule.effect, res.rule.side, std::nullopt, {}, std::nullopt, os.name,
                               {}, e.lifetime};
        entry.objective = i;
        state.rule_effects.push_back(std::move(entry));
        events.push_back(event::ObjectiveStateChanged{rule, res.rule.side, i, area.name, os.name, false});
    }
}

// The review of M181: "each time you target this model's unit with a Stratagem, roll one D6" (Power of the Rosette) is
// heard and resolved wherever its unit is (Rapid Ingress targets one in Strategic Reserves; a stratagem can target an
// embarked unit), and its D6 is the targeting's: rolled although the unit was destroyed after it (a stratagem used as
// an enemy unit's targets are selected: its rules wait for that unit's attacks, 05.04.04).
bool heard_anywhere(const GameState& state, const RecordEffect& e, std::optional<UnitId> unit) {
    // M202 (D-232, OR3): an OFFICER embarked within a TRANSPORT that can issue Orders there.
    if (unit && state.army_rules && orders_in_play(*state.army_rules) && embarked_officer(state, e, *unit)) return true;
    if (!unit || !e.trigger || !contains(e.trigger->on, RecordTrigger::StratagemTargets)) return false;
    return find_unit_anywhere(state, *unit) != nullptr;
}

std::vector<UnitId> select_candidates(const GameState& state, const RuleResolution& res, const RecordSelect& sel);

// M181b (D-199, F1, F4): an effect whose later step needs the unit its selection makes (Combat Embarkation's embark,
// Miraculous Saviour's set-up engaged with it) is used only while that selection has a unit to select.
// M207 (D-237): and an effect whose selections "become" the units of its later steps, only while each has a unit.
// M208 (D-238): and one whose step has its TRANSPORT's units disembark, only while a unit is embarked within it.
bool selection_found(const GameState& state, const TriggeredRule& r, const RecordEffect& e) {
    const bool passengers = std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
        const auto* d = std::get_if<RecordDisembarkStep>(&st);
        return d != nullptr && d->passengers;
    });
    if (passengers && (!r.unit || embarked_units(state, *r.unit).empty())) return false;
    if (reassigns_unit(e)) {
        RuleResolution res;
        res.rule = r;
        return std::all_of(e.steps.begin(), e.steps.end(), [&](const RecordStep& st) {
            const auto* sel = std::get_if<RecordSelect>(&st);
            return sel == nullptr || sel->becomes == RecordBecomes::Nothing || !select_candidates(state, res, *sel).empty();
        });
    }
    const bool needs = std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
        const auto* p = std::get_if<RecordPlaceUnit>(&st);
        const auto* em = std::get_if<RecordEmbarkStep>(&st);
        return (p != nullptr && p->engage_selected) || (em != nullptr && em->selected);
    });
    if (!needs) return true;
    for (const RecordStep& st : e.steps) {
        if (const auto* sel = std::get_if<RecordSelect>(&st)) {
            RuleResolution res;
            res.rule = r;
            return !select_candidates(state, res, *sel).empty();
        }
    }
    return true;
}

// M208 (D-238): "that unit (or any TRANSPORT it is embarked within)" (Bold Leadership): heard while its unit is embarked.
bool secures_from_transport(const RecordEffect& e) {
    return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
        const auto* x = std::get_if<RecordSecure>(&st);
        return x != nullptr && x->from_transport;
    });
}

// Whether triggered rule `r` can still be used (its subject on the battlefield, its limit not spent).
bool usable(const GameState& state, const TriggeredRule& r) {
    if (!selection_found(state, r, effect_of(state, r))) return false;  // M181b (D-199)
    // Codex on PR 125 (D-174): a stratagem used on a unit just destroyed (Broodguard Impulse: "even though it was just
    // destroyed") is resolved although its TARGET is no longer on the battlefield.
    const std::optional<RecordStratagem>& st = state.army_rules->records.at(r.record).stratagem;
    const bool just_destroyed = st && st->target.just_destroyed;
    // M168b (D-175): a rule that sets its own unit up from Reserves is used only while the unit is there (Codex review:
    // Falsehood's bearer on the battlefield cannot destroy a model it would not replace).
    if (r.unit && places_own_unit(effect_of(state, r))) {
        return find_in_reserves(state, *r.unit) != nullptr && !limit_spent(state, r);
    }
    // M174 (D-187, TK1): a marker set up anywhere for its unit, wherever its unit is (Strategic Reserves too).
    if (r.unit && places_own_marker(effect_of(state, r))) {
        const Unit* u = find_unit_anywhere(state, *r.unit);
        return u != nullptr && !is_destroyed(*u) && !limit_spent(state, r);
    }
    // M174b (D-189): a rule of an embarked unit ("if": {"embarked": true}) or a stratagem whose TARGET is embarked
    // (Burning Vengeance, Aggressive Disembarkation): used while the unit is embarked within a TRANSPORT on the
    // battlefield.
    const RecordEffect& re = effect_of(state, r);
    // M188 (D-214, RP3): an activation's definition activated for a unit in Strategic Reserves (REANIMATION CRYPTS), or
    // aboard a TRANSPORT there.
    if (r.unit && !re.activation.empty() && find_in_reserves_or_aboard(state, *r.unit) != nullptr) {
        return !limit_spent(state, r);
    }
    if (r.unit && ((re.trigger && re.trigger->embarked) || (st && (st->target.embarked || st->target.embarked_in_targeted)))) {
        return embarked_on_battlefield(state, *r.unit) && !limit_spent(state, r);
    }
    // M208 (D-238): its unit embarked within a TRANSPORT on the battlefield (one not there secures nothing).
    if (r.unit && secures_from_transport(re) && embarked_on_battlefield(state, *r.unit)) return !limit_spent(state, r);
    // M181 (D-198, F9): "if this model was destroyed by those attacks" is used with its unit gone too.
    const bool killed = re.trigger && re.trigger->destroyed_self;
    if (r.unit && !just_destroyed && !killed && !on_battlefield(state, *r.unit) && !heard_anywhere(state, re, r.unit)) {
        return false;
    }
    // M163 (D-169): a trigger's units that read the rules used this phase are read again as it is used (Debt to the
    // Soulforge's contract is invoked as the Dark Pact is made, not after it).
    const RecordEffect& e = effect_of(state, r);
    if (r.unit && e.trigger && state.army_rules->records.at(r.record).reads_used) {
        const Unit* u = state.find_unit(*r.unit);
        if (u == nullptr) return false;
        // M179 (D-196): an enemy unit's trigger names that unit ("each time an enemy unit within 6\" of this Psyker is
        // selected to Fall Back": Transfixing Gaze), so its units are read for the trigger's unit and the rule's own
        // condition ("if": {"unit": {"used": ...}}) for the rule's.
        const bool enemy = e.trigger->units && e.trigger->units->friendly == std::optional<bool>(false) && r.about &&
                           *r.about != *r.unit;
        const Unit* x = enemy ? state.find_unit(*r.about) : u;
        if (e.trigger->units && (x == nullptr || !record_unit_matches(state, *e.trigger->units, r.side, *x))) return false;
        if (e.trigger->unit_if && !record_unit_matches(state, *e.trigger->unit_if, r.side, *u)) return false;
    }
    if (psychic_spent(state, r)) return false;  // M174 (D-187, PS1)
    return !limit_spent(state, r);
}

RuleResolution& running(GameState& state) {
    if (!state.flow.rule_running) throw std::logic_error("D-150: no triggered rule is being resolved");
    return *state.flow.rule_running;
}

void next_step(RuleResolution& res) {
    res.step += 1;
    res.started = false;
    res.owed.clear();
}

void gain_cp(GameState& state, Side side, int amount, Events& events) {
    int& cp = state.command_points[side_index(side)];
    cp += amount;  // 15.01 / 08.02: CP gained (no cap on other sources in 08.02, 15.01 or the app; D-150)
    events.push_back(event::CommandPointGained{side, cp});
    // M181 (D-198, F6): "each time your opponent gains a CP as the result of an ability" (Spy Network): once per CP a
    // rule gains (every record gain is an ability's), but not one such a rule gains itself (own decision: two of them
    // would answer each other without end).
    if (!trigger_in_play(state, RecordTrigger::OpponentGainsCp)) return;
    if (state.flow.rule_running) {
        const RecordEffect& e = effect_of(state, state.flow.rule_running->rule);
        if (e.trigger && contains(e.trigger->on, RecordTrigger::OpponentGainsCp)) return;
    }
    for (int n = 0; n < amount; ++n) {
        Trigger t;
        t.kind = RecordTrigger::OpponentGainsCp;
        t.gained_by = side;
        (void)fire_trigger(state, t, events);
    }
}

// The mortal wounds the current step inflicts: a failed test's, or a mortal_wounds step's.
const RecordMortalWounds& current_mortal_wounds(const RecordEffect& e, const RuleResolution& res) {
    const RecordStep& st = e.steps.at(res.step);
    if (const auto* t = std::get_if<RecordTest>(&st)) return t->fail.value();
    if (const auto* r = std::get_if<RecordRollStep>(&st)) {
        if (res.success) return r->success.value();  // M159 (D-165): a success's
        return r->table.at(res.row.value()).mortal_wounds.value();  // M149
    }
    if (const auto* d = std::get_if<RecordDetonate>(&st)) return d->table.at(res.row.value()).mortal_wounds.value();  // D-175
    return std::get<RecordMortalWounds>(st);
}

// Whether the mortal wounds being inflicted are psychic attacks (22.03): a pool's, or the step's mortal wounds'.
bool current_psychic(const RecordEffect& e, const RuleResolution& res) {
    if (const auto* p = std::get_if<RecordPool>(&e.steps.at(res.step))) return p->psychic;  // M159 (D-165)
    if (std::holds_alternative<RecordDestroyModel>(e.steps.at(res.step))) return false;     // M168 (D-174)
    if (std::holds_alternative<RecordDetonate>(e.steps.at(res.step))) return false;         // M168b (D-175)
    return current_mortal_wounds(e, res).psychic;
}

// M159 (D-165): the unit a step's filter is measured from: the rule's unit (its own models: `models`), or the unit its
// trigger is about ("from": "trigger").
// M167 (D-173 section 11): "from": "unit" is the rule's unit, measured from every model of it (rule_source_models is
// read only for the rule's own models, "from" absent).
const Unit* measured_unit(const GameState& state, const RuleResolution& res, RecordFrom from) {
    if (from == RecordFrom::Transport) {
        // M174b (D-189, TP2): the TRANSPORT the rule's unit is embarked within (on the battlefield).
        const EmbarkedUnit* in = res.rule.unit ? find_embarked(state, *res.rule.unit) : nullptr;
        const Unit* t = in != nullptr ? state.find_unit(in->transport) : nullptr;
        return t != nullptr && !is_destroyed(*t) ? t : nullptr;
    }
    const std::optional<UnitId> id = from == RecordFrom::Trigger ? res.rule.about : res.rule.unit;
    const Unit* u = id ? state.find_unit(*id) : nullptr;
    return u != nullptr && !is_destroyed(*u) ? u : nullptr;
}

// The models a step's filter is measured from in the rule's own unit: the trigger's (`models`, "who": "models"), or
// else its attachment's (an enhancement's bearer, one part of an attached unit: Forge's Blessing's "within 12\" of the
// bearer", M163, D-169), never every model of an attached unit.
std::vector<ModelId> rule_source_models(const GameState& state, const RuleResolution& res, const Unit& from) {
    if (!res.rule.models.empty()) return res.rule.models;
    if (!records_in_play(state) || !res.rule.unit || from.id != *res.rule.unit) return {};
    for (const RecordAttachment& a : state.army_rules->attachments) {
        if (a.record == res.rule.record && a.side == res.rule.side && a.unit == res.rule.unit) {
            return sources_in(from, a.models);
        }
    }
    return {};
}

// M160 (D-166, M4): the distance a move step's unit moves without a roll: its "instead" for a unit of that filter ("or
// up to 12\" if it is a MOUNTED unit"), or its fixed "up_to".
std::optional<int> move_step_fixed_in(const GameState& state, const RuleResolution& res, const RecordMoveStep& mv,
                                      const Unit& u) {
    if (mv.instead_if && record_unit_matches(state, *mv.instead_if, res.rule.side, u, res.rule.unit)) {
        return mv.instead_up_to;
    }
    if (mv.up_to.is_fixed()) return mv.up_to.fixed_value();
    return std::nullopt;
}

// M160 (D-166, M4): "Otherwise, your unit can make a Fall Back move": the move step's unit is engaged (not solely with
// AIRCRAFT units, which don't stop a Normal move: 23.02).
bool move_step_falls_back(const GameState& state, const RecordMoveStep& mv, const Unit& u) {
    return mv.fall_back_if_engaged && is_engaged(state, u) && !engaged_solely_with_aircraft(state, u);
}

// M181b (D-199, F3): a move step that is a Fall Back move of up to its distance (Acrobatic Escape), made while its unit
// can make it (engaged, and not barred from falling back by a rule).
bool fall_back_step_blocked(const GameState& state, const RecordEffect& e, const Unit& u) {
    return record_move_step_problem(state, u, e).has_value() || record_cannot_fall_back(state, u);
}

std::vector<UnitId> units_of(const GameState& state, RecordUnits which, const RecordUnitFilter& filter,
                             const RuleResolution& res, RecordFrom from = RecordFrom::Rule) {
    std::vector<UnitId> out;
    switch (which) {
        case RecordUnits::Trigger:  // M159 (D-165): the unit the trigger is about
            if (res.rule.about && on_battlefield(state, *res.rule.about)) out.push_back(*res.rule.about);
            break;
        case RecordUnits::Each:  // M159 (D-165): a roll's unit rolled for (wounded at the roll)
            break;
        case RecordUnits::Subject:
            if (res.rule.unit && on_battlefield(state, *res.rule.unit)) out.push_back(*res.rule.unit);
            break;
        case RecordUnits::Selected:
            for (const UnitId u : res.selected) {
                if (on_battlefield(state, u)) out.push_back(u);
            }
            break;
        case RecordUnits::Filter: {
            if (from == RecordFrom::Victim) {
                // M168 (D-174): measured from the destroyed unit's last model as it was (05.04.06).
                if (!res.rule.about_model) break;
                const float range = inches_to_mm(static_cast<float>(filter.within_in));
                for (const Unit& u : state.units) {
                    if (is_destroyed(u) || !record_unit_matches(state, filter, res.rule.side, u, res.rule.unit)) continue;
                    const std::optional<float> d = model_distance_to_unit(pose_of(*res.rule.about_model), u);
                    if (filter.within_in > 0 && !(d && within(*d, range))) continue;
                    out.push_back(u.id);
                }
                break;
            }
            if (from == RecordFrom::Selected) {
                // M181 (D-198, F5): measured from each unit the effect selected, those units included ("the target and
                // each other enemy unit within 6\" of it": Thundershock).
                for (const Unit& u : state.units) {
                    if (is_destroyed(u) || !record_unit_matches(state, filter, res.rule.side, u, res.rule.unit)) continue;
                    const bool near = std::any_of(res.selected.begin(), res.selected.end(), [&](UnitId id) {
                        const Unit* s = state.find_unit(id);
                        return s != nullptr && !is_destroyed(*s) &&
                               (s->id == u.id || measured_from(state, filter, *s, {}, u, nullptr));
                    });
                    if (near) out.push_back(u.id);
                }
                break;
            }
            // M159 (D-165, K2): measured from the rule's models (or the trigger's unit), "own" its own selection.
            const Unit* origin = measures(filter) ? measured_unit(state, res, from) : nullptr;
            if (measures(filter) && origin == nullptr) break;
            const std::vector<ModelId> models =
                from == RecordFrom::Rule && origin != nullptr ? rule_source_models(state, res, *origin) : std::vector<ModelId>{};
            for (const Unit& u : state.units) {  // on the battlefield, in unit order
                if (is_destroyed(u) || !record_unit_matches(state, filter, res.rule.side, u, res.rule.unit)) continue;
                if (origin != nullptr && !measured_from(state, filter, *origin, models, u, nullptr)) continue;
                out.push_back(u.id);
            }
            break;
        }
    }
    return out;
}

// The units a "select" step can select: the units hit by the subject's attacks ("hit"), or the units of the filter's
// side that are not destroyed (own decision: an army's units in strategic reserves or embarked are in it too), in unit
// order.
std::vector<UnitId> select_candidates_of(const GameState& state, const RuleResolution& res, const RecordSelect& sel);

std::vector<UnitId> select_candidates(const GameState& state, const RuleResolution& res, const RecordSelect& sel) {
    std::vector<UnitId> out = select_candidates_of(state, res, sel);
    if (sel.other && res.rule.unit) std::erase(out, *res.rule.unit);  // M203 (D-233, CN5): "other" units
    if (sel.once_each) {
        // M164 (D-170): not a unit an entry of this rule in force (its side's) selected. M168 (D-174): or of any rule of
        // its side under the same selection name ("named"), and up to the times a "selected_up_to" block gives it
        // (Regenerating Monstrosity).
        std::erase_if(out, [&](UnitId u) {
            const auto n = std::count_if(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& x) {
                const bool same = x.record == res.rule.record || (sel.once_each_named && x.name == sel.as);
                return same && x.side == res.rule.side && contains(x.selected, u);
            });
            if (n == 0) return false;
            const Unit* unit = find_unit_anywhere(state, u);
            return unit == nullptr || n >= record_selection_times(state, *unit, sel.as);
        });
    }
    return out;
}

std::vector<UnitId> select_candidates_of(const GameState& state, const RuleResolution& res, const RecordSelect& sel) {
    std::vector<UnitId> out;
    const std::optional<UnitId> owner = res.rule.unit;  // M159 (D-165): "own": the rule's own selection
    // M168b (D-175): "moved_over": the enemy units the trigger's move passed over (its candidates).
    // M181 (D-198, F5): and the units a named weapon targeted (the has_shot trigger's candidates).
    if (sel.hit || sel.destroyer || sel.units.moved_over ||
        (sel.targets && !sel.weapons.empty())) {  // M168 (D-174): the destroyer is the trigger's candidate too
        for (const UnitId u : res.rule.candidates) {
            const Unit* x = state.find_unit(u);
            if (x == nullptr || is_destroyed(*x)) continue;
            if (record_unit_matches(state, sel.units, res.rule.side, *x, owner) ||
                (sel.others && record_unit_matches(state, *sel.others, res.rule.side, *x, owner))) {  // M209 (D-239, F2)
                out.push_back(u);
            }
        }
        return out;
    }
    if (sel.targets) {  // M165 (D-171): "selected as the target of one or more of your unit's attacks"
        if (!res.rule.unit) return out;
        for (const UnitId u : selected_attack_targets(state, *res.rule.unit)) {
            const Unit* x = state.find_unit(u);
            if (x != nullptr && !is_destroyed(*x) && record_unit_matches(state, sel.units, res.rule.side, *x, owner)) {
                out.push_back(u);
            }
        }
        return out;
    }
    if (sel.charge_targets) {
        // M181b (D-199, F1): "one ... unit that was one of those charge targets and is eligible to embark within this
        // TRANSPORT ... If every model in that unit is within 3\" of this TRANSPORT" (18.02): the charge targets the
        // trigger's unit selected, its charge move not begun.
        const std::optional<MoveInProgress>& mv = state.flow.move;
        if (!mv || mv->type != MoveType::Charge || !res.rule.about || mv->unit != *res.rule.about) return out;
        for (const UnitId u : mv->targets) {
            const Unit* x = state.find_unit(u);
            if (x == nullptr || is_destroyed(*x) || !record_unit_matches(state, sel.units, res.rule.side, *x, owner)) continue;
            if (sel.embark && (!res.rule.unit || rule_embark_problem(state, u, *res.rule.unit, 0))) continue;
            out.push_back(u);
        }
        std::sort(out.begin(), out.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
        return out;
    }
    // M149 (D-151): "within X\" of and visible to your unit": measured from the subject (on the battlefield, as the
    // units selected must be, app 01.02.04). M159 (D-165): or from the trigger's unit, and "engaged".
    if (measures(sel.units)) {
        const Unit* from = measured_unit(state, res, sel.from);
        if (from == nullptr) return out;
        const std::vector<ModelId> models =
            sel.from == RecordFrom::Rule ? rule_source_models(state, res, *from) : std::vector<ModelId>{};
        // M168 (D-174): another record's addition to this rule's range from its models (Crown of Worms: "add 3\" to the
        // range of the bearer's ... abilities").
        RecordUnitFilter measured = sel.units;
        if (measured.within_in > 0 && sel.from == RecordFrom::Rule) {
            measured.within_in += rule_range_bonus_in(state, res.rule.side, record_name(state, res.rule.record), *from,
                                                      models);
        }
        for (const Unit& u : state.units) {
            if (is_destroyed(u) || !record_unit_matches(state, sel.units, res.rule.side, u, owner)) continue;
            if (!measured_from(state, measured, *from, models, u, nullptr)) continue;
            // M209 (D-239, F7): "one friendly ... unit ... wholly within 6\" of this TRANSPORT ... it can embark" (Mount Up!).
            if (sel.embark && (!res.rule.unit || rule_embark_problem(state, u.id, *res.rule.unit, sel.units.wholly_within_in))) {
                continue;
            }
            out.push_back(u.id);
        }
        return out;
    }
    const auto add = [&](const Unit& u) {
        if (!is_destroyed(u) && record_unit_matches(state, sel.units, res.rule.side, u, owner)) out.push_back(u.id);
    };
    if (sel.in_reserves) {  // M179 (D-196, F5): "a friendly SPACE WOLVES unit in strategic reserves"
        for (const Unit& u : state.reserves) add(u);
        // M188 (D-214, RP3): "each of your NECRONS units in Reserves" is those embarked within a TRANSPORT in Strategic
        // Reserves too (20.01). A pick of one (D-196's, for its ingress move) stays the units that can arrive (20.04).
        for (const EmbarkedUnit& e : state.embarked) {
            if (sel.all && find_in_reserves(state, e.transport) != nullptr) add(e.unit);
        }
        std::sort(out.begin(), out.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
        return out;
    }
    for (const Unit& u : state.units) add(u);
    for (const Unit& u : state.reserves) add(u);
    for (const EmbarkedUnit& e : state.embarked) add(e.unit);
    std::sort(out.begin(), out.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
    return out;
}

// M209 (D-239, F3): one or more friendly models of the filter, on the battlefield, within N" of the rule's models of `own`
// (the bearer's; its own unit's models count).
bool friendly_model_near(const GameState& state, const RuleResolution& res, const Unit& own, const RecordUnitFilter& f,
                         int within_in) {
    const float range = inches_to_mm(static_cast<float>(within_in));
    const std::vector<ModelId> from = rule_source_models(state, res, own);
    return std::any_of(state.units.begin(), state.units.end(), [&](const Unit& u) {
        if (u.side != res.rule.side || is_destroyed(u)) return false;
        return std::any_of(u.models.begin(), u.models.end(), [&](const Model& m) {
            if (m.wounds_remaining <= 0 || !record_model_matches(f, u, m)) return false;
            return std::any_of(own.models.begin(), own.models.end(), [&](const Model& b) {
                return (from.empty() || contains(from, b.id)) && bases_within(pose_of(b), pose_of(m), range);
            });
        });
    });
}

// M158 (D-164, C10): the net modifier of a roll step's D6: "add" if the rule's unit is of the filter "if", or for each
// unit on the battlefield of the filter "per" (own decision: not capped, the rule's own count).
int roll_step_modifier(const GameState& state, const RuleResolution& res, const RecordRollStep& x) {
    if (x.modifiers.empty()) return 0;
    const Unit* own = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    int net = 0;
    for (const RecordRollModifier& m : x.modifiers) {
        if (m.if_subject) {
            if (own != nullptr && record_unit_matches(state, *m.if_subject, res.rule.side, *own)) net += m.add;
        } else if (m.per) {
            for (const Unit& u : state.units) {
                if (!is_destroyed(u) && record_unit_matches(state, *m.per, res.rule.side, u)) net += m.add;
            }
        } else if (m.near_models) {
            if (own != nullptr && friendly_model_near(state, res, *own, *m.near_models, m.near_in)) net += m.add;
        } else if (m.engaged_with && res.rule.about_model) {
            // M181 (D-198, F9): "+2 if this model was engaged with an enemy WARLORD unit": the rule's model as it stood
            // when destroyed (its last position, 05.04.06).
            for (const UnitId id : engaged_with_model(state, *res.rule.about_model, res.rule.side)) {
                const Unit* e = state.find_unit(id);
                if (e != nullptr && record_unit_matches(state, *m.engaged_with, res.rule.side, *e)) {
                    net += m.add;
                    break;
                }
            }
        }
    }
    return net;
}

// The modifiers of a test for `unit` (D-147's pipeline: a record source each).
std::vector<Modifier> test_modifiers(const GameState& state, const RuleResolution& res, const RecordTest& test,
                                     const Unit& unit) {
    std::vector<Modifier> out;
    for (const RecordTestModifier& x : test.modifiers) {
        // M158 (D-164, C10): only for a tested unit of the filter ("if that enemy unit is Below Half-strength").
        if (x.unit_if && !record_unit_matches(state, *x.unit_if, res.rule.side, unit)) continue;
        if (x.of) {
            const float range = inches_to_mm(static_cast<float>(x.within_in));
            const bool near = std::any_of(state.units.begin(), state.units.end(), [&](const Unit& v) {
                if (is_destroyed(v) || !record_unit_matches(state, *x.of, res.rule.side, v)) return false;
                const std::optional<float> d = unit_distance(unit, v);
                return d && within(*d, range);
            });
            if (!near) continue;
        }
        Modifier m;
        m.op = x.add > 0 ? ModifierOp::Add : ModifierOp::Subtract;
        m.amount = DiceExpr::fixed(std::abs(x.add));
        m.source.record = res.rule.record;
        out.push_back(m);
    }
    return out;
}

// Starts resolving `r` (01.03.02: its turn in the queue has come): its use, its persisting entry (app 01.02.02), the
// core abilities it grants for the battle (written into the models, as M146's grants), then its steps.
bool is_stratagem_record(const GameState& state, std::uint32_t record) {
    return state.army_rules->records.at(record).stratagem.has_value();
}

// The core abilities an effect grants, written into the models (as M146's grants; M149: removed when its entry ends,
// end_rule_effects): a triggered effect's to its unit's models (`r.models` where given), a "selected" effect's to the
// `selected` units' (M158, D-164), each only to the models of its "models" filter. With `option`, the blocks of that
// option of a choice (D-150: they hold once it is chosen); without, the blocks of no option.
void write_core_grants(GameState& state, const TriggeredRule& r, const RecordEffect& e, const std::vector<UnitId>& selected,
                       std::optional<std::uint32_t> option) {
    const bool for_selected = e.who == RecordWho::Selected;
    // M188 (D-214, SM1): the models a select_model step selected (its entry keeps them).
    std::vector<ModelId> selected_models;
    if (for_selected) {
        if (const ActiveRuleEffect* x = entry_of(state, r)) selected_models = x->selected_models;
    }
    std::vector<UnitId> units = for_selected ? selected : std::vector<UnitId>{};
    if (!for_selected && r.unit) units.push_back(*r.unit);
    for (std::size_t bi = 0; bi < e.blocks.size(); ++bi) {
        const auto* g = std::get_if<RecordGrant>(&e.blocks[bi]);
        // M163 (D-169): a stratagem's keyword for the battle too (never removed: its entry lasts the battle).
        if (g == nullptr || (!g->core_ability && g->keyword.empty())) continue;
        const std::uint32_t o = bi < e.block_option.size() ? e.block_option[bi] : 0;
        // M161 (D-167): every option; M181b (D-199, F5): or a set of options holding this one.
        if (option ? (*option != kEveryOption && o != *option + 1 && !(o > 0 && option_set_holds(*option, o - 1))) : o != 0) {
            continue;
        }
        for (const UnitId id : units) {
            Unit* u = find_any_unit(state, id);
            if (u == nullptr) continue;
            // M177 (D-193, F3): under a "while" of keywords alone, a unit that has them ("If your unit has KILL TEAM,
            // your unit has Deep Strike"): read for the unit, as write_grants reads a passive one, so a leader without
            // the keyword is not left out of its unit's grant.
            if (e.while_unit && static_filter(*e.while_unit) && !record_unit_matches(state, *e.while_unit, r.side, *u)) {
                continue;
            }
            for (Model& m : u->models) {
                if (!for_selected && !r.models.empty() && !contains(r.models, m.id)) continue;
                // M188 (D-214, SM1): a model selected: that model's alone.
                if (for_selected && !selected_models.empty() && !contains(selected_models, m.id)) continue;
                if (e.models && !record_model_matches(*e.models, *u, m)) continue;  // M158 (D-164, W3)
                // M168 (D-174): under a "while" of the unit's state, a conditional grant (read by grant_holds_now).
                const bool conditional = e.while_on_battlefield || (e.while_unit && !static_filter(*e.while_unit));
                const GrantedRule grant{r.record, g->core_ability, g->keyword, {},
                                        conditional ? std::optional<std::uint32_t>(r.effect) : std::nullopt};
                if (!contains(m.granted, grant)) m.granted.push_back(grant);
            }
        }
    }
}

// The effect's persisting entry (app 01.02.02) and the core abilities it grants, written into the models (as M146's
// grants; M149: removed when the entry ends, end_rule_effects).
// M168 (D-174, own decision): a stratagem's W for the battle (Eye of the Gods) is added as it is used to its models' W and
// wounds remaining (as M161's W is when the game is built), once: the entry it keeps is for display.
void add_stratagem_wounds(GameState& state, const TriggeredRule& r, const RecordEffect& e, std::optional<UnitId> unit) {
    if (!state.army_rules->records.at(r.record).stratagem || e.lifetime != RuleLifetime::Battle || !unit) return;
    Unit* u = state.find_unit(*unit);
    if (u == nullptr) return;
    for (const RecordBlock& b : e.blocks) {
        const auto* m = std::get_if<RecordModify>(&b);
        if (m == nullptr || m->value != ModifiedValue::Wounds) continue;
        const int n = m->modifier.amount.fixed_value();
        for (Model& model : u->models) {
            if (!r.models.empty() && !contains(r.models, model.id)) continue;
            if (e.models && !record_model_matches(*e.models, *u, model)) continue;
            model.characteristics.wounds += n;
            model.wounds_remaining += n;
        }
    }
}

// M208 (D-238): a "selected" effect whose units are selected by a roll for each unit its trigger is about (Tripwires).
bool selects_by_rolling_for_trigger(const RecordEffect& e) {
    return e.who == RecordWho::Selected && std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
               const auto* x = std::get_if<RecordRollStep>(&st);
               return x != nullptr && x->success_select && x->units == RecordUnits::Trigger;
           });
}

void begin_effect(GameState& state, const TriggeredRule& r, const RecordEffect& e) {
    std::string name;
    for (const RecordStep& st : e.steps) {
        // M151 (D-153): the choice's name. M168 (D-174, Codex on PR 125): the name the effect's choice and selection
        // keep (one, checked at load): an unnamed step leaves it (Feed the Swarm's choice after its "regenerated").
        if (const auto* s = std::get_if<RecordSelect>(&st); s != nullptr && !s->as.empty()) name = s->as;
        if (const auto* m = std::get_if<RecordSelectModel>(&st); m != nullptr && !m->as.empty()) name = m->as;  // M206
        if (const auto* c = std::get_if<RecordChoose>(&st); c != nullptr && !c->as.empty()) name = c->as;
    }
    // M188 (D-214, SM1): a model selected once each keeps an entry (the models it selected) for the effect's "for".
    const bool keeps_models = std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
        const auto* sm = std::get_if<RecordSelectModel>(&st);
        return sm != nullptr && sm->once_each;
    });
    if (!e.blocks.empty() || !name.empty() || keeps_models) {
        // A new use replaces the entry still in force for the same subject (own decision); the core abilities the
        // replaced entry granted end with it (M158, D-164: a "selected" effect's selected units' too).
        const std::optional<UnitId> unit = entry_unit(state, r);
        // M168 (D-174, Codex on PR 125): a stratagem's use on a TARGET model replaces only that model's entry.
        const std::optional<RecordStratagem>& st = state.army_rules->records.at(r.record).stratagem;
        const bool per_model = st && st->target.model;
        const auto replaced = [&](const ActiveRuleEffect& x) {
            if (x.side != r.side || x.unit != unit) return false;
            if (per_model && x.record == r.record && x.models != r.models) return false;
            // M168 (D-174): and the entries of the rule it replaces (Protean Purpose's Singular Purpose), and its own.
            if (!e.replaces.empty() && (x.record == r.record || record_name(state, x.record) == e.replaces)) return true;
            return x.record == r.record && x.effect == r.effect;
        };
        // Codex on PR 121 (D-170): a cumulative effect's use adds its entry beside those in force.
        std::vector<ActiveRuleEffect> ended;
        if (!e.cumulative) {
            std::copy_if(state.rule_effects.begin(), state.rule_effects.end(), std::back_inserter(ended), replaced);
            std::erase_if(state.rule_effects, replaced);
        }
        state.rule_effects.push_back(
            ActiveRuleEffect{r.record, r.effect, r.side, unit, r.models, std::nullopt, name, {}, e.lifetime});
        // M208 (D-238): "each time an enemy unit ends a move ... on a 4+, until the start of your next turn, that enemy
        // unit is stunned" (Tripwires): the units its earlier rolls selected stay so (the same lifetime's end), whatever
        // this roll, for this unit or another, shows.
        if (selects_by_rolling_for_trigger(e)) {
            std::vector<UnitId>& kept = state.rule_effects.back().selected;
            for (const ActiveRuleEffect& x : ended) {
                if (x.record != r.record || x.effect != r.effect) continue;
                for (const UnitId id : x.selected) {
                    if (!contains(kept, id)) kept.push_back(id);
                }
            }
        }
        strip_ended_grants(state, ended);
        // M168 (D-174): a new use that replaces its own entry for the same subject adds no W again (the other
        // characteristics' modifiers are replaced, not stacked).
        const bool renewed = std::any_of(ended.begin(), ended.end(), [&](const ActiveRuleEffect& x) {
            return x.record == r.record && x.effect == r.effect;
        });
        if (!renewed) add_stratagem_wounds(state, r, e, unit);  // M168 (D-174)
    }
    // M158 (D-164): a "selected" effect's grants go to the units selected (SelectRuleTargets); a choice's option's once
    // it is chosen (ChooseRuleOption).
    write_core_grants(state, r, e, {}, std::nullopt);
}

// M161 (D-167, G6): a rider on the rule makes its unit's choice "select both abilities" (every option).
bool every_option_rider(const GameState& state, const TriggeredRule& r) {
    if (!r.unit || !records_in_play(state)) return false;
    const Unit* u = state.find_unit(*r.unit);
    if (u == nullptr) return false;
    const std::vector<RecordRider> riders = record_riders(state, *u, r.record);
    return std::any_of(riders.begin(), riders.end(), [](const RecordRider& x) { return x.both_options; });
}

// M151 (D-153, own decision): a stratagem's choice is made once for its targets: the option an earlier target of the
// same use has (an entry of the record's effect for the side with its option; 15.01: once per phase, so no other use's).
std::optional<std::uint32_t> shared_option(const GameState& state, const TriggeredRule& r) {
    if (!is_stratagem_record(state, r.record)) return std::nullopt;
    const std::optional<UnitId> unit = entry_unit(state, r);
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit != unit && x.option) return x.option;
    }
    return std::nullopt;
}

// M151 (D-153): the option a choice's "unlike" excludes: the one the side's entry of that name has (Predatory
// Imperative: not the Hyper-adaptation selected at the start of the first battle round).
std::optional<std::uint32_t> excluded_option(const GameState& state, const TriggeredRule& r, const RecordChoose& c) {
    if (c.unlike.empty()) return std::nullopt;
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (x.side == r.side && x.name == c.unlike && x.option) return x.option;
    }
    return std::nullopt;
}

// M168 (D-174): a destroy_model step once its models are picked (and rolled for): each destroyed (its rules resolved as
// any destroyed model's, app: Destroyed), then the mortal wounds on the selected unit (06.02); none picked: the first
// candidates where there is no choice (one model, or all of them without a roll).
// M168b (D-175): the unit a destroy_model step destroys models of: the subject, or ("units": "selected") the unit the
// effect selected (Falsehood's).
std::optional<UnitId> destroy_unit_id(const RuleResolution& res, const RecordDestroyModel& d) {
    if (d.units == RecordUnits::Selected) {
        return res.selected.empty() ? std::nullopt : std::optional<UnitId>(res.selected.front());
    }
    return res.rule.unit;
}

const Unit* destroy_subject(const GameState& state, const RuleResolution& res, const RecordDestroyModel& d) {
    const std::optional<UnitId> id = destroy_unit_id(res, d);
    return id ? state.find_unit(*id) : nullptr;
}

// M210 (D-240, LA3): counted dice once rolled (RuleResolution::heal_left: the successes): one model for each, its
// player's pick (the first where every one left is destroyed, or one is left), then the next step.
void destroy_counted_model(GameState& state, RuleResolution& res, const RecordDestroyModel& d, Events& events) {
    Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    const std::vector<ModelId> c = u != nullptr ? destroy_candidates(d, *u) : std::vector<ModelId>{};
    if (c.empty() || res.heal_left <= 0) {  // gone, no dice, or done
        res.heal_left = 0;
        res.faces.clear();
        next_step(res);
        return;
    }
    const ModelId id = res.doomed.empty() ? c.front() : res.doomed.front();
    res.doomed.clear();
    --res.heal_left;
    const Unit before = *u;
    std::erase_if(u->models, [id](const Model& m) { return m.id == id; });
    model_destroyed(state, before, id, events);
    if (const Unit* now = state.find_unit(before.id); now != nullptr && is_destroyed(*now)) {
        unit_destroyed(state, before.id, std::nullopt, true, events, find_model(before, id));
    }
}

void destroy_model_progress(GameState& state, RuleResolution& res, const RecordDestroyModel& d, Events& events) {
    if (d.counted) {
        destroy_counted_model(state, res, d, events);
        return;
    }
    const std::optional<UnitId> subject = destroy_unit_id(res, d);
    Unit* u = subject ? state.find_unit(*subject) : nullptr;
    if (u == nullptr || (res.started && res.doomed.empty())) {  // gone, or done (its mortal wounds inflicted)
        next_step(res);
        return;
    }
    if (!res.started) {
        const std::vector<ModelId> c = destroy_candidates(d, *u);
        if (c.empty()) {
            next_step(res);
            return;
        }
        res.doomed = d.up_to == 0 ? c : std::vector<ModelId>{c.front()};
        res.started = true;
        if (d.on != 0) return;  // their D6s first
    }
    int destroyed = 0;
    for (std::size_t k = 0; k < res.doomed.size(); ++k) {
        if (d.on != 0 && (k >= res.faces.size() || res.faces[k] < d.on)) continue;
        u = state.find_unit(*subject);
        if (u == nullptr) break;
        const auto it = std::find_if(u->models.begin(), u->models.end(), [&](const Model& m) { return m.id == res.doomed[k]; });
        if (it == u->models.end()) continue;
        const Unit before = *u;
        if (d.silent) {
            // M168b (D-175): "ignoring any rules that are triggered when a model is destroyed": the place it stood and
            // the enemy units it was engaged with, for the set-up that follows (Falsehood).
            res.destroyed_at = *it;
            res.engage = engaged_with_model(state, *it, u->side);
            u->models.erase(it);
            record_model_destroyed(state, before, res.doomed[k]);
            ++destroyed;
            continue;
        }
        u->models.erase(it);
        ++destroyed;
        model_destroyed(state, before, res.doomed[k], events);
        if (d.no_deadly_demise) {
            // M204 (D-234, DD1): "instead of using this model's Deadly Demise ability" (Demolition Charges): its own
            // steps roll instead.
            const ModelId gone = res.doomed[k];
            std::erase_if(state.flow.deadly_demises, [&](const DeadlyDemiseInProgress& x) {
                return x.unit == before.id && x.model.id == gone && !x.roll;
            });
        }
        const Unit* now = state.find_unit(before.id);
        if (now != nullptr && is_destroyed(*now)) {
            unit_destroyed(state, before.id, std::nullopt, true, events, find_model(before, res.doomed[k]));
            break;
        }
    }
    res.doomed.clear();
    res.faces.clear();
    if (d.mortal_wounds > 0 && destroyed > 0 && !res.selected.empty() && on_battlefield(state, res.selected.front())) {
        res.wounded = res.selected.front();  // 06.02: its player's casualty order next, then the next step
        res.mortal_rolled = true;
        res.mortal_wounds = destroyed * d.mortal_wounds;
        return;
    }
    next_step(res);
}

// M168 (D-174): an entry of a "tally" effect (its count in `wounds`).
bool keeps_tally(const GameState& state, const ActiveRuleEffect& x) {
    if (!state.army_rules || x.record >= state.army_rules->records.size()) return false;
    const RuleRecord& r = state.army_rules->records[x.record];
    if (x.effect >= r.effects.size()) return false;
    const std::vector<RecordBlock>& blocks = r.effects[x.effect].blocks;
    return std::any_of(blocks.begin(), blocks.end(), [](const RecordBlock& b) { return std::holds_alternative<RecordTally>(b); });
}

// M168 (D-174): the unit a roll of options' dice are rolled for: the rule's unit, else (an army's rule) its side's first
// unit on the battlefield (own decision: a RollDice names a unit; none is the roll's subject).
std::optional<UnitId> option_roll_unit(const GameState& state, const RuleResolution& res) {
    if (res.rule.unit) {
        if (on_battlefield(state, *res.rule.unit)) return res.rule.unit;
        return std::nullopt;
    }
    for (const Unit& u : state.units) {
        if (u.side == res.rule.side && !is_destroyed(u)) return u.id;
    }
    return std::nullopt;
}

// M181b (D-199, F5): the running choice's "up_to" (one to N of its options, a set); 0: one option.
int running_choose_up_to(const GameState& state) {
    if (!state.flow.rule_running) return 0;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    if (res.step >= e.steps.size()) return 0;
    const auto* c = std::get_if<RecordChoose>(&e.steps[res.step]);
    return c != nullptr ? c->up_to : 0;
}

std::optional<std::uint32_t> running_excluded_option(const GameState& state) {
    if (!state.flow.rule_running) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    if (res.step >= e.steps.size()) return std::nullopt;
    const auto* c = std::get_if<RecordChoose>(&e.steps[res.step]);
    return c != nullptr ? excluded_option(state, res.rule, *c) : std::nullopt;
}

// M158 (D-164, F2): a "once_each" choice's option its side has chosen before (each option once per battle).
bool option_spent(const GameState& state, const TriggeredRule& r, std::uint32_t option) {
    return std::any_of(state.rule_uses.begin(), state.rule_uses.end(), [&](const RuleUse& u) {
        return u.record == r.record && u.effect == r.effect && u.side == r.side && u.option == option;
    });
}

// ---- M173 (D-180): the doctrine step ----

// A doctrine step's options: its doctrines, else every doctrine its side's records define (in their order).
std::vector<std::string> doctrine_options(const GameState& state, const TriggeredRule& r, const RecordDoctrineStep& d) {
    if (!d.doctrines.empty()) return d.doctrines;
    std::vector<std::string> out;
    for (const DoctrineRef& x : side_doctrines(*state.army_rules, r.side)) out.push_back(x.name);
    return out;
}

// CD2: an option a selection can't take (each doctrine once per battle, and its extra selections).
bool doctrine_spent(const GameState& state, const TriggeredRule& r, const RecordDoctrineStep& d, const std::string& name) {
    return d.select && !doctrine_selectable(state, r.side, name);
}

std::vector<std::string> doctrine_available(const GameState& state, const TriggeredRule& r, const RecordDoctrineStep& d) {
    std::vector<std::string> out = doctrine_options(state, r, d);
    std::erase_if(out, [&](const std::string& n) { return doctrine_spent(state, r, d, n); });
    return out;
}

const RecordDoctrineStep* running_doctrine_step(const GameState& state) {
    if (!state.flow.rule_running) return nullptr;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    return res.step < e.steps.size() ? std::get_if<RecordDoctrineStep>(&e.steps[res.step]) : nullptr;
}

// The units a doctrine step makes its doctrines active for: the subject, the selection or the trigger's unit, or its
// side's units of its filter on the battlefield, in Strategic Reserves or embarked (in that order); none destroyed.
std::vector<UnitId> doctrine_units(const GameState& state, const RuleResolution& res, const RecordDoctrineStep& d) {
    std::vector<UnitId> out;
    const auto add = [&](std::optional<UnitId> id) {
        const Unit* u = id ? find_unit_anywhere(state, *id) : nullptr;
        if (u != nullptr && !is_destroyed(*u) && !contains(out, u->id)) out.push_back(u->id);
    };
    switch (d.units) {
        case RecordUnits::Subject: add(res.rule.unit); break;
        case RecordUnits::Trigger: add(res.rule.about); break;
        case RecordUnits::Selected:
            for (const UnitId u : res.selected) add(u);
            break;
        case RecordUnits::Each: break;
        case RecordUnits::Filter: {
            const auto of = [&](const Unit& u) {
                if (u.side == res.rule.side && !is_destroyed(u) &&
                    record_unit_matches(state, d.filter, res.rule.side, u, res.rule.unit)) {
                    add(u.id);
                }
            };
            for (const Unit& u : state.units) of(u);
            for (const Unit& u : state.reserves) of(u);
            for (const EmbarkedUnit& x : state.embarked) of(x.unit);
            break;
        }
    }
    return out;
}

// CD1-CD3: `names` made active for each of the step's units, for the effect's lifetime: a doctrine that cannot be
// active for a unit is not (and its active doctrine stays, own decision); otherwise one made active replaces the
// unit's doctrines active before, unless either is "in addition to any other" (an additional one renews its own).
// A selection counts once against each doctrine's once per battle (CD2), whatever the units.
void make_doctrines_active(GameState& state, const RuleResolution& res, const RecordDoctrineStep& d,
                           const std::vector<std::string>& names, Events& events) {
    const ArmyRulesState& ar = *state.army_rules;
    const RecordEffect& e = effect_of(state, res.rule);
    std::vector<DoctrineRef> defs;
    for (const std::string& n : names) {
        if (const std::optional<DoctrineRef> x = find_doctrine(ar, res.rule.side, n)) defs.push_back(*x);
    }
    if (d.select) {
        for (const DoctrineRef& x : defs) {
            state.rule_uses.push_back(RuleUse{x.record, x.effect, res.rule.side, std::nullopt, RuleLimit::OncePerBattle});
        }
    }
    const std::string rule = record_name(state, res.rule.record);
    for (const UnitId id : doctrine_units(state, res, d)) {
        const Unit* u = find_unit_anywhere(state, id);
        if (u == nullptr) continue;
        std::vector<DoctrineRef> made;
        for (const DoctrineRef& x : defs) {
            if (!doctrine_never(state, *u, x.name)) made.push_back(x);
        }
        if (made.empty()) continue;
        const auto doctrine_entry = [&](const ActiveRuleEffect& x) {
            return x.unit == std::optional<UnitId>(id) && x.side == res.rule.side && x.record < ar.records.size() &&
                   x.effect < ar.records[x.record].effects.size() && !ar.records[x.record].effects[x.effect].doctrine.empty();
        };
        std::erase_if(state.rule_effects, [&](const ActiveRuleEffect& x) {
            if (!doctrine_entry(x)) return false;
            if (!d.in_addition) return !x.in_addition;
            return x.in_addition && std::any_of(made.begin(), made.end(), [&x](const DoctrineRef& m) {
                       return m.record == x.record && m.effect == x.effect;
                   });
        });
        for (const DoctrineRef& x : made) {
            ActiveRuleEffect entry{x.record, x.effect, res.rule.side, id, {}, std::nullopt, {}, {}, e.lifetime};
            entry.in_addition = d.in_addition;
            state.rule_effects.push_back(std::move(entry));
            events.push_back(event::DoctrineActive{rule, res.rule.side, id, x.name, d.in_addition});
        }
    }
}

// The doctrine step resolved: its doctrines made active (the one chosen, the only one left, every option, or the used
// rule's), kept for a rule_used rule's "copy".
void doctrine_step_progress(GameState& state, RuleResolution& res, const RecordDoctrineStep& d, Events& events) {
    std::vector<std::string> names;
    if (res.started) {
        names = res.doctrines;  // chosen (ChooseRuleOption)
    } else if (d.copy) {
        names = res.rule.doctrines;
    } else if (d.all) {
        names = doctrine_options(state, res.rule, d);
    } else if (const std::vector<std::string> left = doctrine_available(state, res.rule, d); left.size() == 1) {
        names = left;
    }
    make_doctrines_active(state, res, d, names, events);
    res.doctrines = names;
    next_step(res);
}

// ---- M202 (D-232): the issue_order step ----

// OR2: its player chooses an Order to issue (an OFFICER model, the Order and its unit; no more Orders last), then (OR3)
// the Order's other units where an "order_also" offers some (none of them too; every one: no choice).
std::optional<PendingDecision> issue_order_decision(const GameState& state, const RuleResolution& res,
                                                    const RecordIssueOrder& step) {
    if (res.order_unit) {
        const std::optional<OrderAlso> also = order_also(state, res);
        if (!also || also->every) return std::nullopt;  // progress: none, or every one of them
        decision::SelectRuleTargets d{res.rule.record, res.rule.effect, res.rule.unit, also->candidates, also->up_to};
        d.up_to = true;
        d.or_none = true;
        return PendingDecision{res.rule.side, std::move(d)};
    }
    const std::vector<OrderIssue> issues = order_issues(state, res, step);
    if (issues.empty()) return std::nullopt;  // progress: the step ends
    return PendingDecision{res.rule.side, decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit,
                                                                     static_cast<std::uint32_t>(issues.size() + 1)}};
}

// An Order's issue done (its other units too): the OFFICER's "next" blocks are spent, and the step is ready for its
// next Order.
void end_issue(GameState& state, RuleResolution& res) {
    if (res.order_officer && res.rule.unit) {
        for (const NextOrderBlock& b : next_order_blocks(state, *res.rule.unit, *res.order_officer)) {
            spend_order_blocks(state, res.rule.side, b.owner, {b.block}, true);
        }
    }
    res.order_officer.reset();
    res.order.clear();
    res.order_unit.reset();
    res.order_also_done.clear();
    res.order_also_units.clear();
}

// OR3: the Order also issued to `units` (none: to no other unit), spending its "order_also" block's limit.
// Each "order_also" block that applies is resolved in turn (its units and its limit), then the issue is done.
void issue_order_also(GameState& state, Side side, RuleResolution& res, const std::vector<UnitId>& units, Events& events) {
    const std::optional<OrderAlso> also = order_also(state, res);
    if (also) {
        if (!units.empty()) {
            if (const std::optional<OrderRef> d = find_order(*state.army_rules, side, res.order)) {
                make_order_active(state, side, *d, units, false, record_name(state, res.rule.record), res.rule.unit,
                                  res.order_officer, events);
            }
            if (res.rule.unit) spend_order_blocks(state, side, *res.rule.unit, {also->block}, false);
            res.order_also_units.insert(res.order_also_units.end(), units.begin(), units.end());
        }
        res.order_also_done.push_back(also->block);
        if (order_also(state, res)) return;  // the next block's units
    }
    end_issue(state, res);
}

// No decision: an Order's other units are every one of them (or none), or no Order is left to issue (the step ends).
void issue_order_progress(GameState& state, RuleResolution& res, Events& events) {
    if (res.order_unit) {
        const std::optional<OrderAlso> also = order_also(state, res);
        issue_order_also(state, res.rule.side, res, also && also->every ? also->candidates : std::vector<UnitId>{}, events);
        return;
    }
    res.orders_issued = 0;
    next_step(res);
}

// OR2: the Order chosen is issued (counted against its OFFICER's allowance) and affects its unit; or no more Orders.
void issue_order_chosen(GameState& state, Side side, RuleResolution& res, const RecordIssueOrder& step,
                        std::uint32_t option, Events& events) {
    const std::vector<OrderIssue> issues = order_issues(state, res, step);
    events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, option,
                                             rule_option_label(state, res.rule.record, res.rule.effect, option)});
    if (option >= issues.size()) {
        res.orders_issued = 0;
        next_step(res);
        return;
    }
    const OrderIssue is = issues[option];
    record_issued_order(state, side, is, step.uncounted);
    make_order_active(state, side, is.order, {is.unit}, step.in_addition, record_name(state, res.rule.record), is.issuer,
                      is.officer, events);
    res.orders_issued += 1;
    res.order_officer = is.officer;
    res.order = is.order.name;
    res.order_unit = is.unit;
    if (!is.officer) end_issue(state, res);  // a unit's own Order: no other units
}

bool running_option_spent(const GameState& state, std::uint32_t option) {
    if (!state.flow.rule_running) return false;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    if (res.step >= e.steps.size()) return false;
    if (const auto* d = std::get_if<RecordDoctrineStep>(&e.steps[res.step])) {  // M173 (D-180, CD2)
        const std::vector<std::string> opts = doctrine_options(state, res.rule, *d);
        return option < opts.size() && doctrine_spent(state, res.rule, *d, opts[option]);
    }
    const auto* c = std::get_if<RecordChoose>(&e.steps[res.step]);
    return c != nullptr && c->once_each && option_spent(state, res.rule, option);
}

// M158 (D-164): the current step's own condition on the rule's unit does not hold, as it begins: it is skipped.
// M159 (D-165, K1): the D6s of a pool at `target`: N, or one per model of the rule's unit (its own models where the effect
// is the bearer's), per such model within Engagement Range of `target`, or per wound those models have remaining; at
// most "max_dice".
int pool_dice(const GameState& state, const RuleResolution& res, const RecordPool& pool, const Unit* target) {
    int n = pool.dice;
    if (pool.per == RecordPoolPer::Counted) {
        n = res.rule.count;  // M168 (D-174): a retaliation's dice
    } else if (pool.per == RecordPoolPer::TargetModel) {
        n = target != nullptr ? static_cast<int>(target->models.size()) : 0;  // M204 (D-234, AR1): MINEFIELD
    } else if (pool.per != RecordPoolPer::Fixed) {
        n = 0;
        const Unit* own = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
        for (const Model& m : own != nullptr ? own->models : std::vector<Model>{}) {
            if (!res.rule.models.empty() && !contains(res.rule.models, m.id)) continue;
            if (pool.per == RecordPoolPer::ModelEngaged &&
                (target == nullptr || std::none_of(target->models.begin(), target->models.end(), [&m](const Model& t) {
                     return models_engaged(posed_of(m), posed_of(t));
                 }))) {
                continue;
            }
            n += pool.per == RecordPoolPer::WoundRemaining ? m.wounds_remaining : 1;
        }
    }
    if (pool.max_dice > 0) n = std::min(n, pool.max_dice);
    return n;
}

bool step_skipped(const GameState& state, const RuleResolution& res, const RecordEffect& e) {
    if (res.started || res.row || res.wounded || res.distance || res.success) return false;
    // M159 (D-165, K4): "if_test": the effect's last test (its last unit tested) passed (with a result of N or more),
    // or failed; no test made: the step is not made.
    if (res.step < e.step_gate.size() && e.step_gate[res.step]) {
        const RecordTestGate& g = *e.step_gate[res.step];
        if (!res.test_passed || *res.test_passed != g.passed || res.test_result < g.result_at_least) return true;
    }
    // M164 (D-170): "if_option": the effect's choice chose that option.
    if (res.step < e.step_option.size() && e.step_option[res.step] != 0 &&
        (!res.chosen || *res.chosen + 1 != e.step_option[res.step])) {
        return true;
    }
    if (res.step >= e.step_if.size() || !e.step_if[res.step]) return false;
    const Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
    const bool holds = u != nullptr && record_unit_matches(state, *e.step_if[res.step], res.rule.side, *u);
    const bool unless = res.step < e.step_unless.size() && e.step_unless[res.step];
    return holds == unless;
}

void start_rule(GameState& state, const TriggeredRule& r, Events& events) {
    if (!usable(state, r)) return;  // its subject left the battlefield while it waited (own decision: not resolved)
    const RecordEffect& e = effect_of(state, r);
    if (e.limit != RuleLimit::None) state.rule_uses.push_back(use_of(state, r));  // 01.03.01
    // M174 (D-187, PS1): the psychic levels its unit used this battle round.
    if (e.psychic_level != 0 && r.unit) {
        if (Unit* u = state.find_unit(*r.unit)) u->psychic_levels += e.psychic_level;
    }
    // M149 (D-151): a stratagem's effect was announced by its StratagemUsed.
    if (!is_stratagem_record(state, r.record)) events.push_back(event::RuleUsed{record_name(state, r.record), r.side, r.unit});
    begin_effect(state, r, e);
    RuleResolution res;
    res.rule = r;
    // M174 (D-187, OB1): an objective_state end step's objectives, as the trigger's unit stands now.
    for (const RecordStep& step : e.steps) {
        const auto* os = std::get_if<RecordObjectiveState>(&step);
        if (os == nullptr || !os->end || !r.about) continue;
        if (const Unit* about = state.find_unit(*r.about)) {
            for (const std::uint32_t i : objectives_in_state(state, r.side, *about, os->name)) {
                if (!contains(res.state_objectives, i)) res.state_objectives.push_back(i);
            }
        }
    }
    state.flow.rule_running = std::move(res);
}

// The rule is resolved: the rules triggered by its use resolve next (Despoilers, Empyric Wellspring: "each time this
// unit makes a Dark Pact"), before the window it was used in opens again.
void finish_rule(GameState& state, Events& events) {
    RuleResolution res = running(state);
    state.flow.rule_running.reset();
    if (res.user) res.rule.unit = res.user;  // M207 (D-237): the unit whose rule it is
    if (is_stratagem_record(state, res.rule.record)) return;  // M149 (D-151): no rule triggers on a stratagem's use
    // M159 (D-165, own decision): a rule triggered by another rule's use triggers no rule itself, so no record loops
    // through rule_used (one naming its own rule, or two naming each other); every rider is one step from its rule.
    const RecordEffect& e = effect_of(state, res.rule);
    if (e.trigger && contains(e.trigger->on, RecordTrigger::RuleUsed)) return;
    Trigger t;
    t.kind = RecordTrigger::RuleUsed;
    t.unit = res.rule.unit;
    t.rule = record_name(state, res.rule.record);
    // M159 (D-165, T11): the rule's own test's outcome ("if it passed / its result is N or more").
    t.tested = res.test_passed.has_value();
    t.passed = res.test_passed.value_or(false);
    t.result = res.test_result;
    if (const ActiveRuleEffect* x = entry_of(state, res.rule)) t.option = x->option;  // M162 (D-168)
    t.doctrines = res.doctrines;  // M173 (D-180): a rule_used rule's "copy"
    note_rule_used(state, res);  // M162 (D-168, C3)
    if (t.unit) fire_trigger(state, t, events, true);
}

void resume_shooting(GameState& state, Events& events) {
    DeferredShooting d = std::move(*state.flow.deferred_shooting);
    state.flow.deferred_shooting.reset();
    const Unit* u = state.find_unit(d.unit);
    if (u == nullptr || is_destroyed(*u)) {
        end_firing_deck(state);  // 24.14 step 3: no attacks are left to resolve
        if (state.flow.rule_shooter && state.flow.rule_shooter->unit == d.unit) state.flow.rule_shooter.reset();  // D-175
        return;
    }
    // The models destroyed meanwhile (a Dark Pact's mortal wounds) make no attacks.
    std::erase_if(d.selections, [u](const WeaponSelection& s) { return find_model(*u, s.attacker) == nullptr; });
    if (d.context.type == AttackType::Shooting) {
        // M208 (D-238, own decision): the benefit of cover (13.08), recorded at Select Targets, is judged again here: a
        // rule or a stratagem used "just after an enemy unit has selected its targets" (STALWART PROTECTOR, Festering
        // Miasma's Stealth) or as the unit is selected to shoot ([IGNORES COVER]) changes it for these attacks.
        std::vector<ShotDeclaration> shots;
        std::vector<std::size_t> of;
        for (std::size_t i = 0; i < d.selections.size(); ++i) {
            const WeaponSelection& s = d.selections[i];
            const Unit* target = state.find_unit(s.target);
            if (target == nullptr || is_destroyed(*target)) continue;  // no attacks at it (04.03.03)
            shots.push_back(ShotDeclaration{s.attacker, s.weapon_index, s.profile_index, s.target});
            of.push_back(i);
        }
        const std::vector<WeaponSelection> now = make_weapon_selections(state, *u, d.type, shots);
        for (std::size_t k = 0; k < now.size(); ++k) d.selections[of[k]].benefit_of_cover = now[k].benefit_of_cover;
    }
    if (d.context.type == AttackType::Shooting) note_ranged_attacks(state, d.unit);  // M174 (D-187; Codex on PR 141)
    start_attacks(state, d.unit, d.context, std::move(d.selections), events, d.type);  // 04.03
}

// M208 (D-238): the effect's step that selects the unit that destroyed its trigger's unit ("destroyer"), if any.
const RecordSelect* selects_the_destroyer(const RecordEffect& e) {
    for (const RecordStep& st : e.steps) {
        if (const auto* x = std::get_if<RecordSelect>(&st); x != nullptr && x->destroyer) return x;
    }
    return nullptr;
}

}  // namespace

WindowTiming trigger_window(RecordTrigger kind) {
    switch (kind) {
        case RecordTrigger::StartOfBattleRound: return WindowTiming::StartOfBattleRound;
        case RecordTrigger::StartOfTurn: return WindowTiming::StartOfTurn;
        case RecordTrigger::EndOfTurn: return WindowTiming::EndOfTurn;
        case RecordTrigger::StartOfPhase: return WindowTiming::StartOfPhase;
        case RecordTrigger::EndOfPhase: return WindowTiming::EndOfPhase;
        case RecordTrigger::CommandPhase: return WindowTiming::CommandAbilities;
        case RecordTrigger::SelectedToShoot: return WindowTiming::AfterSelectedToShoot;
        case RecordTrigger::SelectedToFight: return WindowTiming::AfterSelectedToFight;
        case RecordTrigger::HasShot: return WindowTiming::AfterShooting;
        case RecordTrigger::Destroyed: return WindowTiming::AfterDestroyed;
        case RecordTrigger::AttackAllocated: return WindowTiming::AttackAllocated;
        case RecordTrigger::TargetsSelected: return WindowTiming::AfterTargetsSelected;  // M149 (D-151)
        case RecordTrigger::EndsMove: return WindowTiming::AfterMoveEnded;                // M150 (D-152)
        case RecordTrigger::HasFought: return WindowTiming::AfterFighting;  // M159 (D-165)
        case RecordTrigger::DestroysUnit: return WindowTiming::AfterDestroys;  // M159 (D-165)
        case RecordTrigger::DestroysModel: return WindowTiming::AfterDestroysModel;  // M159 (D-165)
        case RecordTrigger::ModelDestroyed: return WindowTiming::AfterModelDestroyed;  // M159 (D-165)
        case RecordTrigger::SetUp: return WindowTiming::AfterSetUp;  // M159 (D-165)
        case RecordTrigger::DeclaresCharge: return WindowTiming::AfterChargeDeclared;  // M159 (D-165)
        case RecordTrigger::SelectedToMove: return WindowTiming::AfterSelectedToMove;  // M159 (D-165)
        case RecordTrigger::ReinforcementsStep: return WindowTiming::StartOfMoveUnits;  // M159 (D-165)
        case RecordTrigger::TestTaken: return WindowTiming::AfterTest;  // M159 (D-165)
        case RecordTrigger::Targeted: return WindowTiming::AfterTargeted;  // M159 (D-165)
        case RecordTrigger::EndsChargeMove: return WindowTiming::AfterChargeMove;  // M159 (D-165)
        case RecordTrigger::RuleUsed: return WindowTiming::AfterRuleUsed;  // M164 (D-170): its optional rules' window
        case RecordTrigger::DeadlyDemise: return WindowTiming::BeforeDeadlyDemise;  // M168 (D-174)
        case RecordTrigger::SuffersMortalWounds: return WindowTiming::BeforeMortalWounds;  // M168b (D-175)
        case RecordTrigger::MakesSurgeMove: return WindowTiming::BeforeSurge;              // M168b (D-175)
        case RecordTrigger::EndsAnyMove: return WindowTiming::AfterMoveEnded;              // M168b (D-175)
        case RecordTrigger::SelectsChargeTargets: return WindowTiming::AfterChargeTargetsSelected;  // M174 (D-187)
        case RecordTrigger::ShootStep:         // M149 (D-151): a stratagem's WHEN at the Shoot decision: no window
        case RecordTrigger::StratagemTargets:  // M149 (D-151): a cost change, read when a stratagem is used
        case RecordTrigger::ConsolidateStep:   // M150 (D-152): a stratagem's WHEN at the Consolidate decision
        case RecordTrigger::Deployed:          // M150 (D-152): mandatory only (a redeploy): no window
        case RecordTrigger::PileInStep:        // M181 (D-198, F1): a stratagem's WHEN at the Pile In decision
        case RecordTrigger::OpponentGainsCp:   // M181 (D-198, F6): mandatory (a D6 for CP)
            break;
    }
    return WindowTiming::AfterDestroyed;
}

std::vector<TriggeredRule> triggered_rules(const GameState& state, const Trigger& t) {
    std::vector<TriggeredRule> out;
    if (!records_in_play(state)) return out;
    const ArmyRulesState& ar = *state.army_rules;
    const Side turn = turn_side(state);
    const auto add = [&out, &ar](TriggeredRule r) {
        // M166 (D-172): a rule about "one or more units ... with this ability" is one use for its side, its first unit's.
        const RecordEffect& re = ar.records[r.record].effects[r.effect];
        const bool one = re.trigger && re.trigger->one_or_more;
        for (TriggeredRule& x : out) {
            if (x.record == r.record && x.effect == r.effect && x.side == r.side && one) return;
            if (x.record == r.record && x.effect == r.effect && x.side == r.side && x.unit == r.unit) {
                for (const ModelId m : r.models) {
                    if (!contains(x.models, m)) x.models.push_back(m);
                }
                return;  // one rule per subject (an attached unit's parts carry the same rule, 19.04)
            }
        }
        out.push_back(std::move(r));
    };
    // M202 (D-232, OR1): an army rule whose trigger has "holders" is heard by each unit of its side on the battlefield of
    // that filter, as that unit's own rule (`by_holder`: an attachment of that unit's, every model of it); the others as
    // their attachment is (a unit's own rule with "holders": by its unit while it is of the filter).
    // M208 (D-238): `lasting`: a stratagem's effect of that index heard as its TARGET's rule (the entry's unit).
    const auto hear = [&](const RecordAttachment& a, bool by_holder, std::optional<std::uint32_t> lasting = std::nullopt) {
        const RuleRecord& rec = ar.records[a.record];
        for (std::uint32_t ei = 0; ei < rec.effects.size(); ++ei) {
            const RecordEffect& e = rec.effects[ei];
            // M174 (D-187, OB1): a stratagem's reaction is heard through its objectives' states (below).
            if (!e.trigger || e.reaction || !contains(e.trigger->on, t.kind)) continue;
            if (lasting ? ei != *lasting : e.lasting) continue;
            const RecordOn& o = *e.trigger;
            // An army rule's "holders" effect is heard only by its holders (below); a unit's own rule with "holders" is
            // heard by its unit while that unit is of the filter (it holds the rule itself).
            if (by_holder ? !o.holders.has_value() : (o.holders.has_value() && !a.unit)) continue;
            if (o.holders) {
                // M207 (D-237): an OFFICER that can issue Orders embarked too (VOX-RELAY: Voice Of Command).
                const Unit* h = a.unit ? state.find_unit(*a.unit) : nullptr;
                if (h == nullptr && a.unit && embarked_officer(state, e, *a.unit)) h = find_unit_anywhere(state, *a.unit);
                if (h == nullptr || !record_unit_matches(state, *o.holders, a.side, *h)) continue;
            }
            if (!phase_matches(o.phase, state.flow.stage) || !player_matches(o.player, a.side, turn)) continue;
            if (o.round != 0 && state.flow.battle_round != o.round) continue;
            // M168b (D-175): a battle round from or up to.
            if (o.from_round != 0 && state.flow.battle_round < o.from_round) continue;
            if (o.to_round != 0 && state.flow.battle_round > o.to_round) continue;
            if (t.kind == RecordTrigger::RuleUsed && o.rule != t.rule) continue;
            // The attachment's unit on the battlefield with a source model left (none: the army's).
            const Unit* holder = nullptr;
            if (a.unit) {
                // M150 (D-152, own decision): "after both players have deployed their armies" holds for a bearer set
                // up in strategic reserves or embarked too (Alien Cunning).
                // M168b (D-175): a rule that sets its own unit up from Reserves (Falsehood's bearer) hears its trigger
                // there.
                // M174 (D-187, TK1): or a marker of its own unit set up anywhere (Teleport Homer).
                // M174b (D-189, TP2): "if this unit is embarked within a Transport unit": heard while it is.
                // The review of M181 (D-198, F3): "each time you target this model's unit with a Stratagem" (Power of
                // the Rosette) wherever the unit is (Rapid Ingress targets one in Strategic Reserves).
                holder = t.kind == RecordTrigger::Deployed || t.kind == RecordTrigger::StratagemTargets ||
                                 places_own_unit(e) || places_own_marker(e) || secures_from_transport(e) || o.embarked ||
                                 (orders_in_play(ar) && embarked_officer(state, e, *a.unit))
                             ? find_unit_anywhere(state, *a.unit)
                             : state.find_unit(*a.unit);
                // M181 (D-198, F9): "if this model was destroyed by those attacks": heard with its model gone (and its
                // unit, if that was its last).
                if (o.destroyed_self ? holder == nullptr
                                     : holder == nullptr || is_destroyed(*holder) || sources_in(*holder, a.models).empty()) {
                    continue;
                }
                if (o.embarked && !embarked_on_battlefield(state, *a.unit)) continue;
                // Codex on PR 121 (D-170): unless the rule asks for its unit on the battlefield (or its TRANSPORT).
                if (o.on_battlefield && state.find_unit(*a.unit) == nullptr) {
                    const EmbarkedUnit* in = find_embarked(state, *a.unit);
                    if (in == nullptr || state.find_unit(in->transport) == nullptr) continue;
                }
                // M203 (D-233, CN5): "if the bearer is on the battlefield": itself, not embarked (Guerrilla Honours).
                if (o.on_battlefield_itself && state.find_unit(*a.unit) == nullptr) continue;
            } else if (o.on_battlefield || o.on_battlefield_itself) {
                continue;  // no unit to be on the battlefield (own decision: a unit's rule only)
            }
            const auto rest = [&](TriggeredRule r) {
                if (o.wounded) {
                    const Unit* u = r.unit ? state.find_unit(*r.unit) : nullptr;
                    if (u == nullptr) return;
                    const bool wounded = std::any_of(u->models.begin(), u->models.end(), [&](const Model& m) {
                        return (r.models.empty() || contains(r.models, m.id)) && is_wounded(*u, m);
                    });
                    if (!wounded) return;
                }
                if (o.unengaged) {  // M150 (D-152): "if this unit is not within Engagement Range of one or more enemy units"
                    const Unit* u = r.unit ? state.find_unit(*r.unit) : nullptr;
                    if (u == nullptr || is_engaged(state, *u)) return;
                }
                if (o.unit_if) {  // M164 (D-170): "if this unit is being led" and the like
                    const Unit* u = r.unit ? state.find_unit(*r.unit) : nullptr;
                    if (u == nullptr) return;
                    // Codex on PR 122 (D-171): an enhancement's condition is its bearer's ("while the bearer is
                    // within 6\" of ...": Parasitic Biomorphology), measured from the bearer, not its whole unit.
                    const bool bearer = rec.key.kind == RuleKind::Enhancement && !a.models.empty();
                    const std::vector<ModelId> own = bearer ? sources_in(*u, a.models) : std::vector<ModelId>{};
                    if (bearer && own.empty()) return;  // the bearer is not on the battlefield
                    if (!record_unit_matches_from(state, *o.unit_if, a.side, *u, own)) return;
                    // M178 (D-195, the review): a rule of the model's own ("if a model with this ability is your
                    // WARLORD": Transhuman Strategist) reads the condition's keywords on its models (19.04: each model
                    // of an attached unit has its own keywords), not on another model of the unit.
                    if (e.who == RecordWho::Models && !a.models.empty() && !o.unit_if->keywords.empty()) {
                        const bool held = std::any_of(u->models.begin(), u->models.end(), [&](const Model& m) {
                            return contains(a.models, m.id) && m.wounds_remaining > 0 &&
                                   std::all_of(o.unit_if->keywords.begin(), o.unit_if->keywords.end(),
                                               [&](const std::string& k) { return model_has_keyword(*u, m, k); });
                        });
                        if (!held) return;
                    }
                }
                // M150 (D-152): its Normal move needs a unit that can make one now (M207, D-237: not where the unit that
                // moves is selected first).
                if (has_move_step(e) && !reassigns_unit(e)) {
                    // M160 (D-166, M4): or its Fall Back move, where the step makes one while the unit is engaged.
                    const Unit* u = r.unit ? state.find_unit(*r.unit) : nullptr;
                    if (u == nullptr || record_move_step_problem(state, *u, e)) return;
                }
                if (e.who == RecordWho::Trigger) {  // M164 (D-170): the attacking unit's
                    if (!r.about) return;
                    r.unit = r.about;
                    r.models.clear();
                }
                if (limit_spent(state, r) || psychic_spent(state, r)) return;  // M174 (D-187, PS1)
                // Own decision: an effect for the battle already in force is not made again (Adaptive Biology's), unless it
                // is cumulative (Codex on PR 121, D-170: Soul Eater's +1 A for each Fight phase).
                if (e.lifetime == RuleLifetime::Battle && e.steps.empty() && !e.cumulative && in_force(state, r)) return;
                add(std::move(r));
            };
            TriggeredRule r{a.record, ei, a.side, std::nullopt, {}, {}};
            // M159 (D-165): an army's rule (its subject the army, once) reads its trigger's unit and conditions as a
            // unit's rule does: only a moment (the start of a phase, ...) is the army's alone.
            const bool army = e.who == RecordWho::Army;
            if (o.units && (t.kind == RecordTrigger::CommandPhase || t.kind == RecordTrigger::EndOfPhase) &&
                holder == nullptr) {
                // M165 (D-171): "In your Command phase, each HARVESTER unit from your army can ..." (Feed the Swarm): an
                // army's rule whose Command phase trigger names units is made for each unit of its side on the
                // battlefield of the filter, as that unit's rule. M175 (D-191, F6): an end_of_phase trigger's too
                // (Vanguard Ambushers: "if a friendly PHOBOS unit is hidden").
                for (const Unit& u : state.units) {
                    if (u.side != a.side || is_destroyed(u) || !record_unit_matches(state, *o.units, a.side, u)) continue;
                    TriggeredRule each = r;
                    each.unit = u.id;
                    rest(std::move(each));
                }
                continue;
            }
            if (army && !is_unit_trigger(t.kind) && !is_either_trigger(t.kind) && t.kind != RecordTrigger::Destroyed &&
                t.kind != RecordTrigger::EndsMove) {
                // the army's rule, once (any of its units on the battlefield); M181 (D-198, F6): an opponent_gains_cp
                // rule hears its opponent's CP only.
                if (t.kind == RecordTrigger::OpponentGainsCp && (!t.gained_by || *t.gained_by == a.side)) continue;
            } else if (is_unit_trigger(t.kind)) {
                if (!t.unit) continue;
                const Unit* u = state.find_unit(*t.unit);
                // M206 (D-236): a model_destroyed trigger of a unit with no model left (its last, or one lost with it) is
                // heard by a friendly unit's rule alone (friend_lost_model below).
                const bool wiped_out = t.kind == RecordTrigger::ModelDestroyed && u != nullptr && is_destroyed(*u);
                if (u == nullptr || (is_destroyed(*u) && !wiped_out)) continue;
                if (wiped_out && (holder == nullptr || holder->id == u->id)) continue;
                if (holder != nullptr ? holder->id != u->id : u->side != a.side) {
                    // M167 (D-173): an enemy unit selected to fight, where the trigger names enemy units ("each time an
                    // enemy unit within Engagement Range of this unit is selected to fight": Mischief Makers), is the
                    // rule's trigger unit.
                    // Only a rule about that enemy unit ("who": "trigger", as the reader allows) hears it.
                    const bool enemy_fights = t.kind == RecordTrigger::SelectedToFight && holder != nullptr &&
                                              e.who == RecordWho::Trigger && u->side != a.side && o.units &&
                                              o.units->friendly == std::optional<bool>(false);
                    // M168b (D-175): "after that enemy unit has shot", where its attacks targeted a unit of the
                    // trigger's "targets" (Guns Blazing): the rule's own unit hears it, about the enemy unit.
                    // M179 (D-196, F3): or where those attacks destroyed a unit of the trigger's "destroyed" (Storm of
                    // Vengeance: "a friendly unit within 6\" of this unit was destroyed").
                    // Only a trigger that names enemy units ("units": {"side": "enemy"}) hears an enemy unit's
                    // shooting: a has_shot rule of the rule's own unit (no "units", or no side) is not about it.
                    const bool enemy_shot = t.kind == RecordTrigger::HasShot && holder != nullptr &&
                                            (o.targets || o.destroyed_units) && u->side != a.side && o.units &&
                                            o.units->friendly == std::optional<bool>(false);
                    // M173 (D-180, CD1): "when a friendly CAPTAIN unit uses its Strategic Acumen ability" (Demi-company
                    // Commander): a rule_used rule whose "units" are friendly hears another friendly unit's use, about
                    // that unit (its doctrines for a "copy").
                    const bool friend_used = t.kind == RecordTrigger::RuleUsed && holder != nullptr &&
                                             u->side == a.side && o.units &&
                                             o.units->friendly == std::optional<bool>(true);
                    // M181 (D-198, F9): "when an enemy unit has fought, if this model was destroyed by those attacks"
                    // (Death Vision of Sanguinius): the rule's unit hears it, about the enemy unit, with the model as it
                    // was (its last position, 05.04.06).
                    const bool killed_self = t.kind == RecordTrigger::HasFought && holder != nullptr && o.destroyed_self &&
                                             u->side != a.side && o.units &&
                                             o.units->friendly == std::optional<bool>(false);
                    // M181 (D-198, F2): "when an enemy unit targets a friendly ... unit within 6\" of the bearer"
                    // (Adept of the Omnissiah): the rule's unit hears a friendly unit targeted, the friendly unit its
                    // subject, about the attacking unit.
                    const bool friend_targeted = t.kind == RecordTrigger::Targeted && holder != nullptr &&
                                                 u->side == a.side && o.units &&
                                                 o.units->friendly == std::optional<bool>(true);
                    // M206 (D-236): "if a friendly ... VEHICLE model is destroyed within 12\" of this model" (Vengeance
                    // for the Omnissiah): the rule's unit hears another friendly unit lose a model (its last too, and
                    // each lost with it), measured to where the model was (05.04.06), about that unit.
                    const bool friend_lost_model = t.kind == RecordTrigger::ModelDestroyed && holder != nullptr &&
                                                   u->side == a.side && o.units &&
                                                   o.units->friendly == std::optional<bool>(true);
                    if (!enemy_fights && !enemy_shot && !friend_used && !killed_self && !friend_targeted &&
                        !friend_lost_model) {
                        continue;
                    }
                    r.about = u->id;
                    if (friend_lost_model) {
                        if (!record_unit_matches(state, *o.units, a.side, *u)) continue;
                        if (measures(*o.units) &&
                            (!t.victim || !measured_from(state, *o.units, *holder, a.models, *u, &*t.victim))) {
                            continue;
                        }
                        r.unit = holder->id;
                        if (e.who == RecordWho::Models) r.models = sources_in(*holder, a.models);
                        rest(std::move(r));
                        continue;
                    }
                    if (killed_self) {
                        if (!record_unit_matches(state, *o.units, a.side, *u)) continue;
                        const auto victim = std::find_if(t.destroyed.begin(), t.destroyed.end(), [&](const AttackVictim& v) {
                            return v.unit == holder->id && (a.models.empty() || contains(a.models, v.model.id));
                        });
                        if (victim == t.destroyed.end()) continue;
                        r.unit = holder->id;
                        r.about_model = victim->model;
                        rest(std::move(r));
                        continue;
                    }
                    if (friend_targeted) {
                        if (!record_unit_matches(state, *o.units, a.side, *u)) continue;
                        // "within 6\" of this unit": the rule's whole unit (an enhancement's bearer's too).
                        if (measures(*o.units) && !measured_from(state, *o.units, *holder, {}, *u, nullptr)) continue;
                        if (!t.other) continue;
                        r.unit = u->id;
                        r.about = t.other;
                        rest(std::move(r));
                        continue;
                    }
                    if (friend_used) {
                        if (!record_unit_matches(state, *o.units, a.side, *u)) continue;
                        r.unit = holder->id;
                        if (e.who == RecordWho::Models) r.models = sources_in(*holder, a.models);
                        r.doctrines = t.doctrines;
                        // rule_used's own facts ("passed", "result_at_least", "option"), as for the rule's own unit
                        if (!unit_trigger_holds(state, a, o, t, *u, r)) continue;
                        rest(std::move(r));
                        continue;
                    }
                    if (enemy_shot) {
                        if (!record_unit_matches(state, *o.units, a.side, *u)) continue;
                        // "Targeted a friendly unit within 3\" of this model": measured as the unit was when targeted
                        // (its snapshot), so casualties don't undo it; a unit targeted without one (04.03.03's new
                        // targets) as it is now.
                        const auto qualifies = [&](const Unit& x) {
                            return record_unit_matches(state, *o.targets, a.side, x) &&
                                   (!measures(*o.targets) || measured_from(state, *o.targets, *holder, a.models, x, nullptr));
                        };
                        const bool targeted = !o.targets || std::any_of(t.targets.begin(), t.targets.end(), [&](UnitId id) {
                            const auto then = std::find_if(t.targeted.begin(), t.targeted.end(),
                                                           [id](const Unit& x) { return x.id == id; });
                            if (then != t.targeted.end()) return qualifies(*then);
                            const Unit* x = state.find_unit(id);
                            return x != nullptr && !is_destroyed(*x) && qualifies(*x);
                        });
                        if (!targeted) continue;
                        if (o.destroyed_units && !unit_trigger_holds(state, a, o, t, *u, r)) continue;
                        r.unit = holder->id;
                        if (e.who == RecordWho::Models) r.models = sources_in(*holder, a.models);
                        rest(std::move(r));
                        continue;
                    }
                }
                if (o.units && !record_unit_matches(state, *o.units, a.side, *u)) continue;
                if (!army) r.unit = u->id;
                if (t.kind == RecordTrigger::RuleUsed) r.doctrines = t.doctrines;  // M173 (D-180)
                if (e.who == RecordWho::Models) r.models = sources_in(*u, a.models);
                // M163 (D-169): "after the bearer has shot": the rule's own models' attacks, whatever its "who".
                std::vector<ModelId> attackers;
                if (o.bearer) attackers = sources_in(*u, a.models);
                if (t.kind == RecordTrigger::HasShot || t.kind == RecordTrigger::HasFought) {  // the subject made attacks
                    if (e.who == RecordWho::Models) {
                        std::erase_if(r.models, [&t](ModelId m) { return !contains(t.shooters, m); });
                        if (r.models.empty()) continue;
                    } else if (t.shooters.empty()) {
                        continue;
                    }
                    if (o.bearer) {
                        std::erase_if(attackers, [&t](ModelId m) { return !contains(t.shooters, m); });
                        if (attackers.empty()) continue;
                    }
                }
                if (!o.hit_with.empty()) {
                    // M181 (D-198, F4): "if this model scored a hit with its Jindarii tox-cycler": a batch of that
                    // weapon's attacks by one of the rule's models scored a hit.
                    const std::vector<ModelId> own = sources_in(*u, a.models);
                    bool scored = false;
                    for (std::size_t h = 0; h < t.hits.size() && h < t.hit_profiles.size(); ++h) {
                        scored = scored || (contains(own, t.hits[h].first) && profile_named(t.hit_profiles[h], o.hit_with));
                    }
                    if (!scored) continue;
                }
                if (t.kind == RecordTrigger::AttackAllocated) {
                    // M163 (D-169, T12): a unit's rule hears an attack allocated to any model of its unit.
                    if (!t.model || (e.who == RecordWho::Models && !contains(r.models, *t.model))) continue;
                    if (e.who == RecordWho::Models) r.models = {*t.model};
                }
                // M159 (D-165, C9): a selection of the units hit by [PSYCHIC] attacks reads their hits only.
                const bool psychic = std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                    const auto* x = std::get_if<RecordSelect>(&st);
                    return x != nullptr && x->psychic;
                });
                // M167 (D-173, G5): a selection of the units hit by attacks made with named weapons reads those hits.
                const std::vector<std::string>* named = nullptr;
                for (const RecordStep& st : e.steps) {
                    const auto* x = std::get_if<RecordSelect>(&st);
                    if (x != nullptr && !x->weapons.empty()) named = &x->weapons;
                }
                // M181 (D-198, F5): a selection of the units a named weapon targeted reads the attacks' targets.
                const RecordSelect* aimed_select = nullptr;
                for (const RecordStep& st : e.steps) {
                    const auto* x = std::get_if<RecordSelect>(&st);
                    if (x != nullptr && x->targets && !x->weapons.empty()) aimed_select = x;
                }
                const bool aimed = aimed_select != nullptr;
                const auto& hits = aimed ? t.aimed : psychic ? t.psychic_hits : t.hits;
                const auto& profiles = aimed ? t.aimed_profiles : t.hit_profiles;
                // M203 (D-233, AT3): a selection of the units hit by attacks of weapons with an ability of their own.
                const std::vector<WeaponAbility>* kinds = nullptr;
                for (const RecordStep& st : e.steps) {
                    const auto* x = std::get_if<RecordSelect>(&st);
                    if (x != nullptr && !x->abilities.empty()) kinds = &x->abilities;
                }
                for (std::size_t h = 0; h < hits.size(); ++h) {
                    const auto& [model, hit] = hits[h];
                    if (named != nullptr && (psychic || h >= profiles.size() || !profile_named(profiles[h], *named))) {
                        continue;
                    }
                    if (kinds != nullptr && (aimed || psychic || h >= t.hit_abilities.size() ||
                                             std::none_of(kinds->begin(), kinds->end(), [&](const WeaponAbility& k) {
                                                 return std::any_of(t.hit_abilities[h].begin(), t.hit_abilities[h].end(),
                                                                    [&k](const WeaponAbility& w) { return w.index() == k.index(); });
                                             }))) {
                        continue;
                    }
                    if ((r.models.empty() || contains(r.models, model)) && (!o.bearer || contains(attackers, model)) &&
                        !contains(r.candidates, hit)) {
                        r.candidates.push_back(hit);
                    }
                }
                // M209 (D-239, F2): a targets_selected rule is about its named weapon's targets.
                if (t.kind == RecordTrigger::TargetsSelected && r.candidates.empty()) continue;
                if (aimed && aimed_select->units.within_in > 0) {
                    // M181 (D-198, F5): "and each other enemy unit within 6\" of the target unit", rolled for when the
                    // target is selected: measured from each target as it was when targeted (its snapshot; one targeted
                    // without one, 04.03.03's new targets, as it is now), so a target the attacks destroyed still
                    // counts. Then in unit order.
                    const std::vector<UnitId> aimed_at = r.candidates;
                    // M209 (D-239, F2): the units that join them: of `units`, or of its "others".
                    const RecordUnitFilter& joins = aimed_select->others ? *aimed_select->others : aimed_select->units;
                    for (const Unit& x : state.units) {
                        if (is_destroyed(x) || contains(r.candidates, x.id) ||
                            !record_unit_matches(state, joins, a.side, x)) {
                            continue;
                        }
                        const bool near = std::any_of(aimed_at.begin(), aimed_at.end(), [&](UnitId id) {
                            const auto then = std::find_if(t.targeted.begin(), t.targeted.end(),
                                                           [id](const Unit& y) { return y.id == id; });
                            const Unit* from = then != t.targeted.end() ? &*then : state.find_unit(id);
                            return from != nullptr && measured_from(state, aimed_select->units, *from, {}, x, nullptr);
                        });
                        if (near) r.candidates.push_back(x.id);
                    }
                }
                if (!unit_trigger_holds(state, a, o, t, *u, r)) continue;  // M159 (D-165)
            } else if (t.kind == RecordTrigger::OpponentGainsCp) {
                // M181 (D-198, F6): the rule's opponent gained the CP.
                if (!t.gained_by || *t.gained_by == a.side) continue;
                if (holder != nullptr && !army) {
                    r.unit = holder->id;
                    if (e.who == RecordWho::Models) r.models = sources_in(*holder, a.models);
                }
            } else if (t.kind == RecordTrigger::StratagemTargets) {
                // M181 (D-198, F3): its player targets the rule's unit with a stratagem: a roll (a cost change is read
                // when the stratagem is used, never queued).
                if (e.stratagem_cost || e.cost_multiply != 0 || holder == nullptr || !t.unit || holder->id != *t.unit) {
                    continue;
                }
                r.unit = holder->id;
            } else if (t.kind == RecordTrigger::EndsAnyMove) {
                // M168b (D-175): the rule's own unit or any enemy unit ends a move (Floating Death).
                const Unit* u = t.unit ? state.find_unit(*t.unit) : nullptr;
                if (u == nullptr || is_destroyed(*u) || holder == nullptr) continue;
                if (!o.moves.empty() && (!t.move || !contains(o.moves, *t.move))) continue;  // M203 (D-233, CN5)
                if (o.units) {
                    // M203 (D-233, CN5): an enemy unit of the filter, measured from the rule's models (its whole unit
                    // with "from": "unit": "within 8\" of the bearer's unit", Tripwires).
                    if (u->side == a.side || !record_unit_matches(state, *o.units, a.side, *u)) continue;
                    if (measures(*o.units) &&
                        !measured_from(state, *o.units, *holder, o.from_unit ? std::vector<ModelId>{} : a.models, *u, nullptr)) {
                        continue;
                    }
                }
                if (u->id != holder->id && u->side == a.side) continue;
                r.unit = holder->id;
                r.about = u->id;
            } else if (is_either_trigger(t.kind)) {
                // M159 (D-165): the rule's own unit (its army's), or an enemy unit measured from the rule's models.
                const Unit* u = t.unit ? find_unit_anywhere(state, *t.unit) : nullptr;
                if (u == nullptr || is_destroyed(*u)) continue;
                if (o.units && !record_unit_matches(state, *o.units, a.side, *u)) continue;
                if (o.units && o.units->friendly == std::optional<bool>(false)) {
                    if (u->side == a.side) continue;
                    if (measures(*o.units) &&
                        (holder == nullptr || state.find_unit(u->id) == nullptr ||
                         !measured_from(state, *o.units, *holder, o.from_unit ? std::vector<ModelId>{} : a.models, *u,
                                        nullptr))) {  // M207 (D-237): "from": "unit" (Reactive Command)
                        continue;
                    }
                    r.about = u->id;
                    if (holder != nullptr && !army) {
                        r.unit = holder->id;
                        if (e.who == RecordWho::Models) r.models = sources_in(*holder, a.models);
                    }
                } else if (o.transport_within_in > 0) {
                    // M207 (D-237): a friendly unit disembarked from a TRANSPORT within N" of the rule's models, on the
                    // battlefield (Mechanised Spearhead): the TRANSPORT as it stands (never a destroyed one, own
                    // decision: an emergency disembark's has left the battlefield).
                    const Unit* from = u->turn_flags.disembarked_from ? state.find_unit(*u->turn_flags.disembarked_from)
                                                                     : nullptr;
                    RecordUnitFilter near;
                    near.within_in = o.transport_within_in;
                    if (u->side != a.side || holder == nullptr || army || state.find_unit(holder->id) == nullptr ||
                        from == nullptr || is_destroyed(*from) ||
                        !measured_from(state, near, *holder, a.models, *from, nullptr)) {
                        continue;
                    }
                    r.about = u->id;
                    r.unit = holder->id;
                    if (e.who == RecordWho::Models) r.models = sources_in(*holder, a.models);
                } else {
                    if (holder != nullptr ? holder->id != u->id : u->side != a.side) continue;
                    if (!army) r.unit = u->id;
                    if (e.who == RecordWho::Models) r.models = sources_in(*u, a.models);
                }
                if (!either_trigger_holds(o, t)) continue;
            } else {
                if (t.kind == RecordTrigger::Destroyed) {
                    const Unit* d = t.unit ? find_unit_anywhere(state, *t.unit) : nullptr;
                    // M159 (D-165): "own" (the holder's selection), and within X" of its last model (05.04.06).
                    if (d == nullptr || !o.units ||
                        !record_unit_matches(state, *o.units, a.side, *d,
                                             holder != nullptr ? std::optional<UnitId>(holder->id) : std::nullopt)) {
                        continue;
                    }
                    if (measures(*o.units) &&
                        (holder == nullptr || !t.victim || !measured_from(state, *o.units, *holder, a.models, *d, &*t.victim))) {
                        continue;
                    }
                    r.about = d->id;
                    // M208 (D-238): a rule that selects the unit that destroyed it ("destroyed by an attack made by a unit
                    // that can FLY": Fiery Vengeance): that enemy unit, or the rule isn't triggered.
                    if (const RecordSelect* by = selects_the_destroyer(e)) {
                        const Unit* x = t.other ? state.find_unit(*t.other) : nullptr;
                        if (x == nullptr || is_destroyed(*x) || x->side == d->side ||
                            !record_unit_matches(state, by->units, a.side, *x)) {
                            continue;
                        }
                        r.candidates = {x->id};
                    }
                }
                if (t.kind == RecordTrigger::EndsMove && !move_ended_near(state, a, o, t, holder)) continue;
                if (holder != nullptr && !army) {
                    r.unit = holder->id;
                    if (e.who == RecordWho::Models) r.models = sources_in(*holder, a.models);
                }
                if (t.kind == RecordTrigger::EndsMove && t.unit && r.unit != t.unit) r.about = t.unit;  // M159 (D-165)
                if (t.kind == RecordTrigger::EndsMove) r.candidates = t.moved_over;  // M168b (D-175): "moved over"
            }
            rest(std::move(r));
        }
    };
    for (const RecordAttachment& a : ar.attachments) {
        hear(a, false);
        if (a.unit || !ar.records[a.record].orders) continue;
        const std::vector<RecordEffect>& fx = ar.records[a.record].effects;
        if (std::none_of(fx.begin(), fx.end(), [](const RecordEffect& e) { return e.trigger && e.trigger->holders; })) {
            continue;
        }
        const auto hold = [&](const Unit& u) {
            if (u.side != a.side || is_destroyed(u)) return;
            RecordAttachment each = a;
            each.unit = u.id;
            each.models.clear();
            hear(each, true);
        };
        for (const Unit& u : state.units) hold(u);
        for (const EmbarkedUnit& in : state.embarked) hold(in.unit);  // M207 (D-237): those embarked_officer lets issue
    }
    // M208 (D-238): a stratagem's lasting triggers, while in force for its TARGETs.
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (!x.unit || !ar.records.at(x.record).effects.at(x.effect).lasting) continue;
        RecordAttachment held;
        held.record = x.record;
        held.side = x.side;
        held.unit = x.unit;
        hear(held, false, x.effect);
    }
    // M174 (D-187, OB1): a stratagem's reactions, heard while an objective is in a state one of its uses made: an enemy
    // unit (of its trigger's units) ending a move within range of it.
    if (t.kind == RecordTrigger::EndsAnyMove && t.unit) {
        const Unit* u = state.find_unit(*t.unit);
        std::vector<std::pair<std::uint32_t, Side>> heard;
        for (const ActiveRuleEffect& x : state.rule_effects) {
            if (!x.objective || u == nullptr || is_destroyed(*u) || u->side == x.side) continue;
            if (std::find(heard.begin(), heard.end(), std::pair{x.record, x.side}) != heard.end()) continue;
            heard.emplace_back(x.record, x.side);
            const RuleRecord& rec = ar.records.at(x.record);
            for (std::uint32_t ei = 0; ei < rec.effects.size(); ++ei) {
                const RecordEffect& e = rec.effects[ei];
                if (!e.reaction || !contains(e.trigger->on, t.kind)) continue;
                if (!record_unit_matches(state, *e.trigger->units, x.side, *u)) continue;
                TriggeredRule r{x.record, ei, x.side, u->id, {}, {}};
                r.about = u->id;
                add(std::move(r));
            }
        }
    }
    return out;
}

namespace {

// M162 (D-168): a window's victim and units hit, kept only for a faction stratagem in play that reads them.
bool stratagem_reads(const GameState& state, bool (*reads)(const RecordStratagem&)) {
    const ArmyRulesState& ar = *state.army_rules;
    return std::any_of(ar.records.begin(), ar.records.end(),
                       [reads](const RuleRecord& r) { return r.stratagem && reads(*r.stratagem); });
}

std::vector<UnitId> window_wounded(const GameState& state, const Trigger& t) {
    if (t.kind != RecordTrigger::HasShot || !stratagem_reads_wounded(state)) return {};
    std::vector<UnitId> out = t.wounded;
    std::sort(out.begin(), out.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
    return out;
}

// M175 (D-191, F3): a has_shot window's units that lost models to the attacks (their victims' units, in unit order), kept
// only for a faction stratagem in play whose TARGET reads them ("lost_models").
std::vector<UnitId> window_lost_models(const GameState& state, const Trigger& t) {
    if (t.kind != RecordTrigger::HasShot || !stratagem_reads(state, [](const RecordStratagem& s) { return s.target.lost_models; })) {
        return {};
    }
    std::vector<UnitId> out;
    for (const AttackVictim& v : t.destroyed) {
        if (std::find(out.begin(), out.end(), v.unit) == out.end()) out.push_back(v.unit);
    }
    std::sort(out.begin(), out.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
    return out;
}

// M176 (D-192, F1): a has_shot window's units the attacks targeted (in unit order), kept only for a faction stratagem in
// play whose has_shot TARGET reads them ("targeted").
std::vector<UnitId> window_targets(const GameState& state, const Trigger& t) {
    if (t.kind != RecordTrigger::HasShot ||
        !stratagem_reads(state, [](const RecordStratagem& s) {
            // M177 (D-193, the review): or a unit embarked within a TRANSPORT the attacks targeted (Burning Vengeance).
            return (s.target.targeted || s.target.embarked_in_targeted) &&
                   std::find(s.when.on.begin(), s.when.on.end(), RecordTrigger::HasShot) != s.when.on.end();
        })) {
        return {};
    }
    std::vector<UnitId> out = t.targets;
    std::sort(out.begin(), out.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
    return out;
}

// M176 (D-192, F6): an ends_move window's enemy units its Fall Back move's unit was engaged with as it began.
std::vector<UnitId> window_left(const Trigger& t) {
    return t.kind == RecordTrigger::EndsMove ? t.left : std::vector<UnitId>{};
}

std::optional<UnitId> window_victim(const GameState& state, const Trigger& t) {
    if (t.kind != RecordTrigger::DestroysUnit ||
        !stratagem_reads(state, [](const RecordStratagem& s) { return s.when.victim.has_value(); })) {
        return std::nullopt;
    }
    return t.other;
}

// M168 (D-174): whether a stratagem in play selects the unit that destroyed its WHEN's unit ("destroyer").
bool selects_destroyer(const GameState& state) {
    const ArmyRulesState& ar = *state.army_rules;
    return std::any_of(ar.records.begin(), ar.records.end(), [](const RuleRecord& r) {
        return r.stratagem && std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
                   return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                       const auto* x = std::get_if<RecordSelect>(&st);
                       return x != nullptr && x->destroyer;
                   });
               });
    });
}

// M168 (D-174): a Destroyed window's last model, for a TARGET measured from the destroyed unit (Reclaim Biomass).
std::optional<Model> window_last_model(const GameState& state, const Trigger& t) {
    if (t.kind == RecordTrigger::DeadlyDemise) return t.victim;  // M168 (D-174): the model whose D6 is next
    if (t.kind != RecordTrigger::Destroyed || !t.victim ||
        !stratagem_reads(state, [](const RecordStratagem& s) {
            // M176 (D-192, F11): or a WHEN's destroyed unit measured where it stood ("within range of an objective").
            const bool where = s.when.units && positional_filter(*s.when.units);
            return (s.target.near_trigger_unit > 0 || where) &&
                   std::find(s.when.on.begin(), s.when.on.end(), RecordTrigger::Destroyed) != s.when.on.end();
        })) {
        return std::nullopt;
    }
    return t.victim;
}

std::vector<UnitId> window_hit(const GameState& state, const Trigger& t) {
    std::vector<UnitId> out;
    if (t.kind == RecordTrigger::Destroyed) {
        // M168 (D-174): the unit that destroyed it, for a stratagem's "destroyer" selection (Broodguard Impulse: "the
        // enemy unit that just destroyed"), or a WHEN's "by_enemy" (M176, D-192, F9): an enemy unit of the destroyed one.
        if (!t.other || !t.unit) return out;
        if (!selects_destroyer(state) &&
            !stratagem_reads(state, [](const RecordStratagem& s) { return s.when.by_enemy || s.target.destroyer; })) {
            return out;
        }
        const Unit* by = find_unit_anywhere(state, *t.other);
        const Unit* destroyed = find_unit_anywhere(state, *t.unit);
        if (by != nullptr && destroyed != nullptr && by->side != destroyed->side) out.push_back(*t.other);
        return out;
    }
    if (t.kind != RecordTrigger::HasShot) return out;
    // M165 (D-171): or a stratagem's "hit" selection (Tanglestrike Rounds).
    const ArmyRulesState& ar = *state.army_rules;
    const bool selects_hit = std::any_of(ar.records.begin(), ar.records.end(), [](const RuleRecord& r) {
        return r.stratagem && std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
                   return std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                       const auto* x = std::get_if<RecordSelect>(&st);
                       return x != nullptr && x->hit;
                   });
               });
    });
    if (!selects_hit && !stratagem_reads(state, [](const RecordStratagem& s) { return s.target.hit; })) {
        return out;
    }
    for (const auto& [model, unit] : t.hits) {
        if (!contains(out, unit)) out.push_back(unit);
    }
    std::sort(out.begin(), out.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
    return out;
}

}  // namespace

namespace {

// M206 (D-236): a model_destroyed trigger of a unit with no model left: no stratagem's moment (D-165: its last model's
// is `destroyed`), only a friendly unit's rule hears it.
bool model_of_wiped_out_unit(const GameState& state, const Trigger& t) {
    if (t.kind != RecordTrigger::ModelDestroyed || !t.unit) return false;
    const Unit* u = state.find_unit(*t.unit);
    return u != nullptr && is_destroyed(*u);
}

}  // namespace

bool fire_trigger(GameState& state, const Trigger& t, Events&, bool front) {
    if (!records_in_play(state)) return false;
    const std::vector<TriggeredRule> found = triggered_rules(state, t);
    // M149 (D-151): a side with a faction stratagem it can use at this moment is offered the window too (a side with
    // none is offered nothing more than before).
    // M150 (D-152): a redeploy's trigger (before the battle) opens no window.
    // M164 (D-170): a rule's use opens one only for an optional rule it triggers (Unholy Bloodshed).
    const bool window = t.kind != RecordTrigger::Deployed &&
                        ((t.kind != RecordTrigger::RuleUsed && !model_of_wiped_out_unit(state, t)) ||
                         std::any_of(found.begin(), found.end(),
                                     [&state](const TriggeredRule& r) { return effect_of(state, r).optional; }));
    bool stratagem = false;
    if (window) {
        StratagemMoment moment{trigger_window(t.kind), t.unit, false, t.move, false};
        if (t.kind == RecordTrigger::SetUp) moment.how = t.how;  // M159 (D-165)
        if (t.kind == RecordTrigger::TestTaken) {
            moment.battle_shock = t.battle_shock;
            moment.passed = t.passed;
        }
        moment.victim = window_victim(state, t);  // M162 (D-168)
        moment.hit = window_hit(state, t);
        moment.last_model = window_last_model(state, t);  // M168 (D-174)
        moment.wounded = window_wounded(state, t);
        moment.lost_models = window_lost_models(state, t);  // M175 (D-191, F3)
        moment.targets = window_targets(state, t);          // M176 (D-192, F1)
        moment.left = window_left(t);                       // M176 (D-192, F6)
        stratagem = can_use_faction_stratagem(state, Side::A, moment) || can_use_faction_stratagem(state, Side::B, moment);
    }
    if (found.empty() && !stratagem) return false;
    const Side active = active_side(state);
    std::vector<QueuedRule> q;
    for (const Side side : {active, opponent(active)}) {  // 01.03.02: the active player's rules first
        StratagemWindow w{trigger_window(t.kind), std::nullopt, t.unit, 0, {}, {}, {}};
        w.sides = {side};
        w.moved = t.move;  // M150 (D-152): the move an ends_move trigger is about
        if (t.kind == RecordTrigger::SetUp) w.how = t.how;  // M159 (D-165)
        if (t.kind == RecordTrigger::TestTaken) {
            w.battle_shock = t.battle_shock;
            w.passed = t.passed;
        }
        w.victim = window_victim(state, t);  // M162 (D-168)
        w.hit = window_hit(state, t);
        w.last_model = window_last_model(state, t);  // M168 (D-174)
        w.wounded = window_wounded(state, t);
        w.lost_models = window_lost_models(state, t);  // M175 (D-191, F3)
        w.targets = window_targets(state, t);          // M176 (D-192, F1)
        w.left = window_left(t);                       // M176 (D-192, F6)
        for (const TriggeredRule& r : found) {
            if (r.side != side) continue;
            if (effect_of(state, r).optional) {
                w.triggered.push_back(r);
            } else {
                q.push_back(QueuedRule{std::nullopt, r});  // own decision: a player's mandatory rules first
            }
        }
        if (window) q.push_back(QueuedRule{std::move(w), {}});
    }
    std::vector<QueuedRule>& queue = state.flow.rule_queue;
    queue.insert(front ? queue.begin() : queue.end(), q.begin(), q.end());
    return true;
}

bool open_moment_window(GameState& state, const Trigger& t) {
    if (!records_in_play(state)) return false;
    const Side active = active_side(state);
    StratagemWindow w{trigger_window(t.kind), std::nullopt, t.unit, 0, {}, {}, {}};
    w.sides = {active, opponent(active)};
    for (const TriggeredRule& r : triggered_rules(state, t)) {
        if (effect_of(state, r).optional) w.triggered.push_back(r);
    }
    open_offer_window(state, std::move(w));
    return state.flow.window.has_value();
}

// ---- M168 (D-174): retaliations (Brutal Attrition, Selfless Demise) ----

void note_retaliation(GameState& state, UnitId attacker, const Unit& target, RetaliatePer per, WeaponKind kind, int n,
                      const Unit* victim_unit, const Model* victim) {
    if (n <= 0 || !records_in_play(state)) return;
    const ArmyRulesState& ar = *state.army_rules;
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (x.side != target.side || x.unit != std::optional<UnitId>(target.id) || x.record >= ar.records.size()) continue;
        const RuleRecord& rec = ar.records[x.record];
        if (x.effect >= rec.effects.size()) continue;
        for (const RecordBlock& b : rec.effects[x.effect].blocks) {
            const auto* r = std::get_if<RecordRetaliate>(&b);
            if (r == nullptr || r->per != per || (r->type && *r->type != kind)) continue;
            // "if one or more enemy CHARACTER models were destroyed": only the victims of its filter count.
            if (r->victim && (victim_unit == nullptr || victim == nullptr ||
                              !record_model_matches(*r->victim, *victim_unit, *victim))) {
                continue;
            }
            auto it = std::find_if(state.flow.retaliations.begin(), state.flow.retaliations.end(), [&](const RetaliationCount& c) {
                return c.record == x.record && c.side == x.side && c.unit == target.id && c.attacker == attacker &&
                       c.as == r->as;
            });
            if (it == state.flow.retaliations.end()) {
                state.flow.retaliations.push_back(RetaliationCount{x.record, x.side, target.id, attacker, 0, r->as});
                it = std::prev(state.flow.retaliations.end());
            }
            it->dice += n;
            if (r->max_dice > 0) it->dice = std::min(it->dice, r->max_dice);
        }
    }
}

void queue_retaliations(GameState& state, UnitId attacker) {
    if (state.flow.retaliations.empty()) return;
    const ArmyRulesState& ar = *state.army_rules;
    std::vector<QueuedRule> q;
    const auto dice_of = [&](const RetaliationCount& c, const std::string& as) {
        int n = 0;
        for (const RetaliationCount& o : state.flow.retaliations) {
            if (o.record == c.record && o.side == c.side && o.unit == c.unit && o.attacker == c.attacker && o.as == as) {
                n += o.dice;
            }
        }
        return n;
    };
    for (const RetaliationCount& c : state.flow.retaliations) {
        if (c.attacker != attacker || c.dice <= 0) continue;
        const RuleRecord& rec = ar.records.at(c.record);
        for (std::uint32_t ei = 0; ei < rec.effects.size(); ++ei) {
            const RecordEffect& e = rec.effects[ei];
            if (!e.retaliation || e.retaliation_count != c.as) continue;
            // M168 (D-174): "instead": not when the named count has dice too.
            if (!e.retaliation_unless.empty() && dice_of(c, e.retaliation_unless) > 0) continue;
            // Own decision: the army's (no subject), so a unit the attacks destroyed still retaliates (Selfless Demise:
            // "each time a model in your unit is destroyed").
            TriggeredRule r{c.record, ei, c.side, std::nullopt, {}, {}};
            // M168 (D-174): a count of the unit's own kills (Glut of Souls, Specimens for the Spider) is the unit's: its
            // subject.
            if (c.unit == c.attacker) r.unit = c.unit;
            // M168b (D-175): Mortal Thralls' count is its DAMNED unit's, the unit that suffers the mortal wounds.
            if (c.as == kMortalThralls) r.unit = c.unit;
            // M210 (D-240, LA3): the wounds enemy models lost are its unit's ("one model from your unit is destroyed").
            if (rec.counts_enemy_wounds) r.unit = c.unit;
            r.about = attacker;
            r.count = c.dice;
            q.push_back(QueuedRule{std::nullopt, r});
        }
    }
    std::erase_if(state.flow.retaliations, [attacker](const RetaliationCount& c) { return c.attacker == attacker; });
    state.flow.rule_queue.insert(state.flow.rule_queue.end(), q.begin(), q.end());
}

void note_wounds_lost(GameState& state, const Unit& before, const std::vector<DamageResult>& steps) {
    if (!any_record(state, &RuleRecord::counts_enemy_wounds)) return;
    // A unit embarked or in reserves (a disembark's hazard rolls, 18.04 / 18.05) is within Engagement Range of nothing: its
    // models keep the places they left the battlefield from. A destroyed unit stays in `units`, with no models.
    if (state.find_unit(before.id) == nullptr) return;
    if (std::none_of(steps.begin(), steps.end(), [](const DamageResult& d) { return d.wounds_lost > 0; })) return;
    const ArmyRulesState& ar = *state.army_rules;
    // "after the attacking unit has finished making its attacks"; own decision: wounds lost outside attacks (a rule's
    // mortal wounds, a deadly demise) are rolled for at once, counted as the losing unit's own.
    const UnitId cause = state.flow.attack ? state.flow.attack->attacker : before.id;
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (x.side == before.side || !x.unit || x.record >= ar.records.size()) continue;
        const RuleRecord& rec = ar.records[x.record];
        if (!rec.counts_enemy_wounds || x.effect >= rec.effects.size()) continue;
        const std::vector<RecordBlock>& blocks = rec.effects[x.effect].blocks;
        const bool counts = std::any_of(blocks.begin(), blocks.end(), [](const RecordBlock& b) {
            const auto* r = std::get_if<RecordRetaliate>(&b);
            return r != nullptr && r->per == RetaliatePer::EnemyWoundLost;
        });
        const Unit* own = counts ? state.find_unit(*x.unit) : nullptr;
        if (own == nullptr || is_destroyed(*own)) continue;
        // "Each time an enemy model loses a wound while that model's unit is within Engagement Range of your unit": judged
        // for each attack's damage with the unit as it stood before it (own decision: the wounds of the last engaged model
        // count, those the others lose after it don't).
        Unit standing = before;
        int lost = 0;
        for (const DamageResult& d : steps) {
            if (!units_engaged(standing, *own)) break;
            lost += d.wounds_lost;
            if (d.destroyed) std::erase_if(standing.models, [&d](const Model& m) { return m.id == d.model; });
        }
        if (lost == 0) continue;
        auto it = std::find_if(state.flow.retaliations.begin(), state.flow.retaliations.end(), [&](const RetaliationCount& c) {
            return c.record == x.record && c.side == x.side && c.unit == *x.unit && c.attacker == cause;
        });
        if (it == state.flow.retaliations.end()) {
            state.flow.retaliations.push_back(RetaliationCount{x.record, x.side, *x.unit, cause, 0, {}});
            it = std::prev(state.flow.retaliations.end());
        }
        it->dice += lost;
    }
    if (!state.flow.attack) queue_retaliations(state, cause);
}

bool fire_targeted(GameState& state, UnitId attacker, const std::vector<WeaponSelection>& selections, Events& events,
                   bool front) {
    if (!trigger_in_play(state, RecordTrigger::Targeted)) return false;
    std::vector<UnitId> targets;
    for (const WeaponSelection& s : selections) {
        if (std::find(targets.begin(), targets.end(), s.target) == targets.end()) targets.push_back(s.target);
    }
    std::sort(targets.begin(), targets.end(), [](UnitId a, UnitId b) { return a.v < b.v; });
    if (front) std::reverse(targets.begin(), targets.end());  // each queued at the front: in unit order still
    bool fired = false;
    for (const UnitId target : targets) {
        Trigger t;
        t.kind = RecordTrigger::Targeted;
        t.unit = target;
        t.other = attacker;
        fired = fire_trigger(state, t, events, front) || fired;
    }
    return fired;
}

bool fire_retargeted(GameState& state, UnitId attacker, const std::vector<WeaponSelection>& selections, Events& events) {
    if (!records_in_play(state)) return false;
    const bool targeted = fire_targeted(state, attacker, selections, events, true);
    Trigger t;
    t.kind = RecordTrigger::TargetsSelected;
    t.unit = attacker;
    note_aimed(state, attacker, selections, t);
    std::vector<QueuedRule> own;
    for (const TriggeredRule& r : triggered_rules(state, t)) {
        if (!effect_of(state, r).optional) own.push_back(QueuedRule{std::nullopt, r});
    }
    state.flow.rule_queue.insert(state.flow.rule_queue.begin(), own.begin(), own.end());
    return targeted || !own.empty();
}

namespace {

// M159 (D-165): whether a record reads the attacks' victims (a has_shot or has_fought trigger's "destroyed").
bool records_read_victims(const GameState& state) {
    const ArmyRulesState& ar = *state.army_rules;
    return std::any_of(ar.attachments.begin(), ar.attachments.end(), [&ar](const RecordAttachment& a) {
        const RuleRecord& r = ar.records[a.record];
        return std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
            // M181 (D-198, F9): or "if this model was destroyed by those attacks" (Death Vision of Sanguinius).
            return e.trigger && (e.trigger->destroyed_units || e.trigger->destroyed_models || e.trigger->destroyed_self);
        });
    }) || std::any_of(ar.records.begin(), ar.records.end(), [](const RuleRecord& r) {
        return r.stratagem && r.stratagem->target.lost_models;  // M175 (D-191, F3): a TARGET's "lost_models"
    });
}

// M159 (D-165, own decision): the models that destroyed a model or unit: the attacking models of the batch being
// resolved (a rule's or a deadly demise's mortal wounds are their unit's: no model).
std::vector<ModelId> destroying_models(const GameState& state, std::optional<UnitId> by) {
    std::vector<ModelId> out;
    const std::optional<AttackFlow>& f = state.flow.attack;
    if (!by || !f || f->attacker != *by || !f->current || deadly_demise_in_progress(state)) return out;
    for (const std::size_t si : f->batches.at(f->current->batch).selections) {
        if (!contains(out, f->selections[si].attacker)) out.push_back(f->selections[si].attacker);
    }
    return out;
}

// M168 (D-174): the weapon (its profile's name) of the attack destroying a model now (empty: none, or a rule's or a
// deadly demise's mortal wounds).
std::string destroying_weapon(const GameState& state, std::optional<UnitId> by) {
    const std::optional<AttackFlow>& f = state.flow.attack;
    if (!by || !f || f->attacker != *by || !f->current || deadly_demise_in_progress(state)) return {};
    const std::vector<std::size_t>& sel = f->batches.at(f->current->batch).selections;
    if (sel.empty()) return {};
    const WeaponSelection& w = f->selections[sel.front()];
    const Unit* u = find_unit_anywhere(state, *by);
    const Model* m = u != nullptr ? find_model(*u, w.attacker) : nullptr;
    if (m == nullptr || w.weapon_index >= m->weapons.size()) return {};
    const Weapon& weapon = m->weapons[w.weapon_index];
    return w.profile_index < weapon.profiles.size() ? weapon.profiles[w.profile_index].name : std::string{};
}

}  // namespace

void model_destroyed_triggers(GameState& state, const Unit& before, const Model& model, Events& events) {
    const std::optional<UnitId> by = mortal_wounds_cause(state, before.id);
    // M168 (D-174): a tally of the enemy models its side's units of a filter destroy (Tally of Pestilence).
    if (const Unit* killer = by ? find_unit_anywhere(state, *by) : nullptr; killer != nullptr && killer->side != before.side) {
        for (ActiveRuleEffect& x : state.rule_effects) {
            if (x.side != killer->side || !keeps_tally(state, x)) continue;
            const RecordEffect& e = state.army_rules->records.at(x.record).effects.at(x.effect);
            for (const RecordBlock& b : e.blocks) {
                const auto* t = std::get_if<RecordTally>(&b);
                if (t != nullptr && record_unit_matches(state, t->destroyed_by, killer->side, *killer)) ++x.wounds;
            }
        }
    }
    // M168 (D-174): a model destroyed by an attack: a retaliation's die (Selfless Demise).
    if (by && state.flow.attack && state.flow.attack->attacker == *by && !deadly_demise_in_progress(state)) {
        const WeaponKind kind =
            state.flow.attack->context.type == AttackType::Fighting ? WeaponKind::Melee : WeaponKind::Ranged;
        note_retaliation(state, *by, before, RetaliatePer::ModelDestroyed, kind, 1);
        // Glut of Souls: an enemy model the unit's attack destroyed, a die of the attacking unit's own.
        const Unit* attacker = find_unit_anywhere(state, *by);
        if (attacker != nullptr && attacker->side != before.side) {
            note_retaliation(state, *by, *attacker, RetaliatePer::DestroysModel, kind, 1, &before, &model);
        }
    }
    const Unit* destroyer = by ? find_unit_anywhere(state, *by) : nullptr;
    const bool enemy = destroyer != nullptr && destroyer->side != before.side;
    // M174 (D-187, CN2): "if this model destroyed an enemy model this phase", recorded only for a record that reads it
    // (own decision: its unit's, as "this_phase": ["destroyed_unit"]).
    if (enemy && any_record(state, &RuleRecord::reads_destroyed_model)) {
        if (Unit* d = state.find_unit(*by)) d->phase_flags.destroyed_model = true;
    }
    if (enemy && state.flow.attack && state.flow.attack->attacker == *by && !deadly_demise_in_progress(state) &&
        records_read_victims(state)) {
        state.flow.attack->destroyed.push_back(AttackVictim{before.id, model});  // "if those attacks destroyed ..."
    }
    // M159 (D-165, own decision): every model but the last: a unit these casualties leave with no model is destroyed
    // (its models' deaths are D-150's `destroyed`), for a rule and a stratagem alike. M206 (D-236): but a friendly unit's
    // rule about "a friendly ... model" hears every one (triggered_rules).
    const Unit* now = state.find_unit(before.id);
    if (now != nullptr && trigger_in_play(state, RecordTrigger::ModelDestroyed)) {
        Trigger t;
        t.kind = RecordTrigger::ModelDestroyed;
        t.unit = before.id;
        t.other = by;
        t.victim = model;
        (void)fire_trigger(state, t, events);
    }
    if (enemy && trigger_in_play(state, RecordTrigger::DestroysModel)) {
        Trigger t;
        t.kind = RecordTrigger::DestroysModel;
        t.unit = by;
        t.other = before.id;
        t.victim = model;
        t.shooters = destroying_models(state, by);
        t.weapon = destroying_weapon(state, by);
        (void)fire_trigger(state, t, events);
    }
}

void unit_destroyed_triggers(GameState& state, UnitId unit, std::optional<UnitId> by, Events& events, const Model* last) {
    // M164 (D-170): "this_phase": ["destroyed_unit"], recorded only with a record in play that reads it.
    if (by && *by != unit && records_in_play(state)) {
        const ArmyRulesState& ar = *state.army_rules;
        if (std::any_of(ar.records.begin(), ar.records.end(), [](const RuleRecord& r) { return r.reads_destroyed_unit; })) {
            Unit* destroyer = state.find_unit(*by);
            const Unit* victim = find_unit_anywhere(state, unit);
            if (destroyer != nullptr && victim != nullptr && destroyer->side != victim->side) {
                destroyer->phase_flags.destroyed_unit = true;
            }
        }
    }
    if (!by || *by == unit || !trigger_in_play(state, RecordTrigger::DestroysUnit)) return;
    const Unit* destroyer = find_unit_anywhere(state, *by);
    const Unit* victim = find_unit_anywhere(state, unit);
    if (destroyer == nullptr || victim == nullptr || destroyer->side == victim->side) return;  // "an enemy unit"
    Trigger t;
    t.kind = RecordTrigger::DestroysUnit;
    t.unit = by;
    t.other = unit;
    t.shooters = destroying_models(state, by);
    if (last != nullptr) t.victim = *last;  // M168 (D-174): "from": "victim"
    (void)fire_trigger(state, t, events);
}

void test_taken(GameState& state, UnitId unit, bool battle_shock, bool passed, Events& events) {
    if (!records_in_play(state) || !trigger_in_play(state, RecordTrigger::TestTaken)) return;
    Trigger t;
    t.kind = RecordTrigger::TestTaken;
    t.unit = unit;
    t.battle_shock = battle_shock;
    t.passed = passed;
    (void)fire_trigger(state, t, events);
}

void fire_or_open_window(GameState& state, const Trigger& t, WindowTiming timing, Events& events) {
    if (!fire_trigger(state, t, events)) open_window(state, timing, t.unit);
}

// M162 (D-168): "if this unit made a Dark Pact this phase": the unit's rules used this phase, kept only with a record in
// play that reads them (RuleRecord::reads_used), so every other state reads and writes as before.
void note_rule_used(GameState& state, const RuleResolution& res) {
    if (!res.rule.unit || !records_in_play(state)) return;
    const ArmyRulesState& ar = *state.army_rules;
    if (std::none_of(ar.records.begin(), ar.records.end(), [](const RuleRecord& r) { return r.reads_used; })) return;
    Unit* u = state.find_unit(*res.rule.unit);
    if (u == nullptr) return;
    const std::string name = record_name(state, res.rule.record);
    if (!contains(u->phase_flags.rules_used, name)) u->phase_flags.rules_used.push_back(name);
    if (res.test_passed.value_or(false) && !contains(u->phase_flags.rules_passed, name)) {
        u->phase_flags.rules_passed.push_back(name);
    }
}

bool trigger_in_play(const GameState& state, RecordTrigger t) {
    if (!records_in_play(state)) return false;
    const ArmyRulesState& ar = *state.army_rules;
    for (const RecordAttachment& a : ar.attachments) {
        const RuleRecord& r = ar.records[a.record];
        if (r.stratagem && contains(r.stratagem->when.on, t)) return true;
        for (const RecordEffect& e : r.effects) {
            if (e.trigger && contains(e.trigger->on, t)) return true;
        }
    }
    return false;
}

bool shot_targets_read(const GameState& state) {
    if (!records_in_play(state)) return false;
    const ArmyRulesState& ar = *state.army_rules;
    for (const RecordAttachment& a : ar.attachments) {
        for (const RecordEffect& e : ar.records[a.record].effects) {
            if (e.trigger && e.trigger->targets && contains(e.trigger->on, RecordTrigger::HasShot)) return true;
            // M181 (D-198, F5): a selection of a named weapon's targets with a range measures from them as targeted.
            const bool aimed_range = std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& st) {
                const auto* x = std::get_if<RecordSelect>(&st);
                return x != nullptr && x->targets && !x->weapons.empty() && x->units.within_in > 0;
            });
            if (aimed_range && e.trigger && contains(e.trigger->on, RecordTrigger::HasShot)) return true;
        }
    }
    return false;
}

void fire_move_ended(GameState& state, Events& events) {
    const EndedMove ended = *state.flow.ended_move;
    state.flow.ended_move.reset();
    const Unit* u = state.find_unit(ended.unit);
    if (u == nullptr || is_destroyed(*u)) return;  // it embarked, or was destroyed, before the rules triggered
    Trigger t;
    t.kind = RecordTrigger::EndsMove;
    t.unit = ended.unit;
    t.move = ended.type;
    t.moved_over = ended.moved_over;  // M168b (D-175)
    t.left = ended.left;              // M176 (D-192, F6)
    (void)fire_trigger(state, t, events);
}

namespace {
// M168b (D-175): the queue's first entry is a rule (or the window) of the targeted trigger, or (M209, D-239) a rule of the
// attacking unit's own for a weapon's new target (fire_retargeted: Tremor Quake).
bool targeted_rule_first(const GameState& state) {
    if (state.flow.rule_queue.empty()) return false;
    const QueuedRule& q = state.flow.rule_queue.front();
    if (q.offer) return q.offer->timing == WindowTiming::AfterTargeted;
    const RecordEffect& e = effect_of(state, q.rule);
    return e.trigger && std::any_of(e.trigger->on.begin(), e.trigger->on.end(), [](RecordTrigger t) {
        return t == RecordTrigger::Targeted || t == RecordTrigger::TargetsSelected;
    });
}
}  // namespace

namespace {

// The queued rule or window that comes next. M168 (D-174, Codex on PR 125): a stratagem's price kept aside until the
// shooting it allows is done (Brutal Example's Bodyguard model after Fire Overwatch's snap shots) waits, as M207's windows
// do (D-237: until the shooting or the surge move their rule allowed is made).
std::vector<QueuedRule>::const_iterator next_queued(const FlowState& f) {
    const bool waits = f.snap_shooter.has_value() || f.deferred_shooting.has_value() || f.rule_shooter.has_value() ||
                       !f.rule_shooters_next.empty() ||  // M204 (D-234)
                       std::any_of(f.surges.begin(), f.surges.end(), [](const SurgeOffer& o) { return o.step; });
    const auto first = std::find_if(f.rule_queue.begin(), f.rule_queue.end(),
                                    [waits](const QueuedRule& q) { return !(q.after_shooting && waits); });
    if (waits || first == f.rule_queue.end() || !first->offer || !first->after_shooting) return first;
    // The shooting or the surge move is made: the rules it triggered (has shot, destroyed: queued last) come before the
    // window set aside opens again.
    const auto triggered = std::find_if(first, f.rule_queue.end(), [](const QueuedRule& q) { return !q.after_shooting; });
    return triggered != f.rule_queue.end() ? triggered : first;
}

}  // namespace

bool triggered_rules_pending(const GameState& state) {
    // M150 (D-152): a rule's move is made through the movement sub-machine first (its rule then goes on). M160 (D-166,
    // M4): its Fall Back move too.
    if (state.flow.move && state.flow.move->rule_move()) return false;
    if (state.flow.rule_running) return true;
    // 05.04.04: the rules wait for the attacking unit's attacks; M168b (D-175, Codex review): but for those triggered as
    // its remaining attacks select new targets (04.03.03), queued at the front: they come before those attacks.
    if (state.flow.attack) return targeted_rule_first(state);
    // M207 (D-237): a window set aside for a rule whose unit now shoots or makes its surge move waits for it.
    return next_queued(state.flow) != state.flow.rule_queue.end() || state.flow.deferred_shooting.has_value();
}

namespace {

// M207 (D-237): the shooting or the surge move a rule's step allows is made before a window set aside for that rule opens
// again (Counterstrategist, in the End of Movement window: the unit shoots, then Fire Overwatch may be offered).
void windows_wait_for_rule(FlowState& f) {
    for (QueuedRule& q : f.rule_queue) {
        if (q.offer) q.after_shooting = true;
    }
}

// M168b (D-175): the long tail's steps resolved at once: a rule's shooting and charge, attacks cancelled or dropped, an
// arrival denied, abilities lent. False: the running step is none of them.
bool long_tail_step(GameState& state, RuleResolution& res, const RecordStep& st, Events& events) {
    const std::string name = record_name(state, res.rule.record);
    if (const auto* embark = std::get_if<RecordEmbarkStep>(&st)) {
        if (embark->selected) {
            // M181b (D-199, F1): "that unit can embark within this TRANSPORT. That enemy unit can then select new charge
            // targets for that charge move" (Combat Embarkation): the selected unit embarks at once (still eligible, as
            // the selection read it), then the charging unit's targets are cleared, back to its Before Moving (11.04).
            const std::optional<UnitId> u = res.selected.empty() ? std::nullopt : std::optional<UnitId>(res.selected.front());
            if (u && res.rule.unit && on_battlefield(state, *u) &&
                !rule_embark_problem(state, *u, *res.rule.unit, embark->wholly_within_in)) {  // M209 (D-239, F7)
                embark_unit(state, res.rule.side, *u, *res.rule.unit, events);
                std::optional<MoveInProgress>& mv = state.flow.move;
                if (embark->new_charge_targets && res.rule.about && mv && mv->type == MoveType::Charge &&
                    mv->unit == *res.rule.about) {
                    mv.reset();
                    events.push_back(event::ChargeTargetsCleared{name, *res.rule.about, res.rule.side});
                }
            }
            next_step(res);
            return true;
        }
        // M174b (D-189, TP1): "Your unit embarks within that TRANSPORT unit" (Duty Is Never Done): the Embark decision.
        if (embark->within_in > 0) {
            // M204 (D-234, EM1): "it can embark within it" (Master Manoeuvrist, HASTY EXTRACTION, MOVE OUT): 18.02's
            // form within the step's distance, within a TRANSPORT of its filter, the unit's choice.
            std::optional<UnitId> charging;
            const std::optional<MoveInProgress>& mv = state.flow.move;
            if (embark->new_charge_targets && res.rule.about && mv && mv->type == MoveType::Charge && mv->unit == *res.rule.about) {
                charging = *res.rule.about;
            }
            if (res.rule.unit && on_battlefield(state, *res.rule.unit)) {
                offer_rule_embark_within(state, *res.rule.unit,
                                         RuleBlockRef{res.rule.record, res.rule.effect, static_cast<std::uint32_t>(res.step)},
                                         charging);
            }
            next_step(res);
            return true;
        }
        if (res.rule.unit && on_battlefield(state, *res.rule.unit)) offer_rule_embark(state, *res.rule.unit, embark->wholly_within_in);
        next_step(res);
        return true;
    }
    if (const auto* out = std::get_if<RecordDisembarkStep>(&st); out != nullptr && out->passengers) {
        // M208 (D-238): each unit embarked within the rule's TRANSPORT in turn (its modes read as it is asked, once the
        // unit before it is set up).
        if (!res.started) {
            res.started = true;
            res.owed.clear();
            for (const Unit* u : res.rule.unit ? embarked_units(state, *res.rule.unit) : std::vector<const Unit*>{}) {
                res.owed.push_back(u->id);
            }
        }
        while (!res.owed.empty()) {
            const UnitId next = res.owed.front();
            res.owed.erase(res.owed.begin());
            if (queue_rule_disembark(state, next, events)) return true;
        }
        next_step(res);
        return true;
    }
    if (std::holds_alternative<RecordDisembarkStep>(st)) {
        // M174b (D-189, TP1): "Your unit can: Make a disembark move" (Burning Vengeance): made before the next step.
        if (res.rule.unit) (void)queue_rule_disembark(state, *res.rule.unit, events);
        next_step(res);
        return true;
    }
    if (const auto* shoot = std::get_if<RecordShootStep>(&st)) {
        // "this model can shoot as if it were your Shooting phase, but it must target only that enemy unit".
        // M203 (D-233, ST3): or the unit the effect selected ("at": "selected"), or any target ("any"; the target noted
        // is its own unit: no restriction), with some models and weapons.
        std::optional<UnitId> at = res.rule.about;
        if (shoot->at == RecordShootAt::Selected) at = res.selected.empty() ? std::nullopt : std::optional<UnitId>(res.selected.front());
        if (shoot->at == RecordShootAt::Any) at = res.rule.unit;
        if (res.rule.unit && at && on_battlefield(state, *res.rule.unit) && on_battlefield(state, *at)) {
            RuleShooting r{res.rule.record, *res.rule.unit, *at, false, false, false, shoot->at == RecordShootAt::Any, {}, {}};
            r.hits_on_sixes = shoot->hits_on_sixes;  // M207 (D-237)
            if (shoot->models) {
                const Unit& own = *state.find_unit(*res.rule.unit);
                for (const Model& m : own.models) {
                    if (record_model_matches(*shoot->models, own, m)) r.models.push_back(m.id);
                }
            }
            r.weapons = shoot->weapons;
            // M174b (D-189, ST2): "Your unit shoots using snap shooting; or, if your unit is at half-strength or below,
            // normal shooting" (Power of the Machine Spirit); "shoot using normal shooting" (Burning Vengeance).
            if (shoot->as == RecordShootAs::Snap) {
                r.snap = true;
                r.normal = shoot->normal_if &&
                           record_unit_matches(state, *shoot->normal_if, res.rule.side, *state.find_unit(*res.rule.unit));
            }
            r.normal_only = shoot->as == RecordShootAs::Normal;
            // M203 (D-233, ST3): a "models" filter none of the unit's models meets: no model can shoot (an empty
            // RuleShooting::models would read as every model).
            if (!shoot->models || !r.models.empty()) {
                allow_rule_shooting(state, std::move(r));  // M204 (D-234): after another rule's unit still to shoot
                windows_wait_for_rule(state.flow);  // M207 (D-237)
            }
        }
        next_step(res);
        return true;
    }
    if (std::holds_alternative<RecordChargeStep>(st)) {
        const std::optional<UnitId> unit = res.rule.unit;
        const std::optional<UnitId> target = res.selected.empty() ? std::nullopt : std::optional<UnitId>(res.selected.front());
        next_step(res);
        if (unit && target && on_battlefield(state, *target)) rule_charge(state, *unit, *target, events);
        return true;
    }
    if (std::holds_alternative<RecordCancelAttacks>(st)) {
        if (res.rule.unit) cancel_rule_unit_attacks(state, *res.rule.unit);
        next_step(res);
        return true;
    }
    if (std::holds_alternative<RecordDropAttacks>(st)) {
        if (res.rule.about && res.rule.unit) drop_attacks_at(state, *res.rule.about, *res.rule.unit, name, events);
        next_step(res);
        return true;
    }
    if (const auto* deny = std::get_if<RecordDenyArrival>(&st)) {
        const bool rolled_ok = deny->on == 0 || (!res.faces.empty() && res.faces.front() >= deny->on);
        if (res.rule.about && rolled_ok) deny_arrival(state, *res.rule.about, name, events);
        res.faces.clear();
        next_step(res);
        return true;
    }
    if (std::holds_alternative<RecordCopyAbilities>(st)) {
        const Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
        if (u != nullptr && !u->models.empty() && !res.selected.empty()) {
            const ModelId bearer = res.rule.models.empty() ? u->models.front().id : res.rule.models.front();
            copy_abilities(state, res.rule.record, res.rule.side, u->id, bearer, res.selected.front(), events);
        }
        next_step(res);
        return true;
    }
    return false;
}

}  // namespace

std::optional<PendingDecision> triggered_rule_decision(const GameState& state) {
    if (!state.flow.rule_running) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    if (res.step >= e.steps.size()) return std::nullopt;
    if (res.wounded) {
        // 06.02: the dice of the mortal wounds (the rule's player's, D-095), then the unit's player's casualty order.
        const Unit* w = state.find_unit(*res.wounded);
        if (w == nullptr || is_destroyed(*w)) return std::nullopt;
        if (!res.mortal_rolled) {
            return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleMortalWounds, *res.wounded}};
        }
        return PendingDecision{w->side, decision::OrderCasualties{w->id}};
    }
    if (step_skipped(state, res, e)) return std::nullopt;  // M158 (D-164): progress skips it
    const RecordStep& st = e.steps[res.step];
    if (const auto* io = std::get_if<RecordIssueOrder>(&st)) return issue_order_decision(state, res, *io);  // M202 (D-232)
    // M174 (D-187): the psychic roll's D6 (PS1; its player's, D-095), the terrain feature selected (TR3) and the
    // objective a secure step selects (OB1), each its player's choice where there is one or more to choose from.
    if (std::holds_alternative<RecordPsychicRoll>(st)) {
        if (!res.rule.unit || !on_battlefield(state, *res.rule.unit)) return std::nullopt;
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, *res.rule.unit}};
    }
    if (const auto* sf = std::get_if<RecordSelectFeature>(&st)) {
        const auto n = static_cast<std::uint32_t>(feature_candidates(state, res.rule.unit, *sf).size());
        if (n == 0) return std::nullopt;
        return PendingDecision{res.rule.side, decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit, n}};
    }
    if (const auto* sm = std::get_if<RecordSelectModel>(&st)) {
        // M188 (D-214, SM1): the model its player selects, where two or more can be (one: progress selects it).
        const auto n = static_cast<std::uint32_t>(select_model_candidates(state, res.rule, *sm).size());
        if (n < 2) return std::nullopt;
        return PendingDecision{res.rule.side, decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit, n}};
    }
    if (const auto* sec = std::get_if<RecordSecure>(&st); sec != nullptr && sec->select) {
        const auto n = static_cast<std::uint32_t>(secure_candidates(state, res.rule.side, res.rule.unit, *sec).size());
        if (n == 0) return std::nullopt;
        return PendingDecision{res.rule.side, decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit, n}};
    }
    if (const auto* sel = std::get_if<RecordSelect>(&st)) {
        if (sel->all) return std::nullopt;  // M176 (D-192, F5): progress selects every candidate
        std::vector<UnitId> candidates = select_candidates(state, res, *sel);
        if (candidates.empty()) return std::nullopt;
        // M163 (D-169): the battle size's count (25.03), and "up to" it.
        const int wanted = state.army_rules->strike_force && sel->count_strike_force != 0 ? sel->count_strike_force
                                                                                           : sel->count;
        const int count = std::min(wanted, static_cast<int>(candidates.size()));
        decision::SelectRuleTargets d{res.rule.record, res.rule.effect, res.rule.unit, std::move(candidates), count};
        d.up_to = sel->up_to && count > 1;
        return PendingDecision{res.rule.side, std::move(d)};
    }
    if (const auto* choose = std::get_if<RecordChoose>(&st)) {
        if (res.rule.unit && !on_battlefield(state, *res.rule.unit)) return std::nullopt;
        if (every_option_rider(state, res.rule)) return std::nullopt;  // M161 (D-167, G6): progress
        if (choose->options == 1 && !choose->objectives) return std::nullopt;  // M181 (D-198, F10): made by progress
        if (shared_option(state, res.rule)) return std::nullopt;  // M151 (D-153): made for an earlier target: progress
        if (choose->once_each) {  // M158 (D-164): every option chosen before (or "unlike"'s): nothing to choose
            const std::optional<std::uint32_t> excluded = excluded_option(state, res.rule, *choose);
            bool any = false;
            for (std::uint32_t o = 0; o < choose->options; ++o) {
                any = any || (o != excluded && !option_spent(state, res.rule, o));
            }
            if (!any) return std::nullopt;
        }
        // M168 (D-174): a choice of objective markers adds one option per objective marker (after the named ones).
        const std::uint32_t markers =
            choose->objectives && state.mission ? static_cast<std::uint32_t>(state.mission->objectives.size()) : 0U;
        if (choose->options + markers == 0) return std::nullopt;  // M176 (D-192, F3): no objective marker: nothing to choose
        return PendingDecision{res.rule.side, decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit,
                                                                         choose->options + markers}};
    }
    if (const auto* ds = std::get_if<RecordDoctrineStep>(&st)) {
        // M173 (D-180): the doctrine its player selects, where two or more are left (one: progress makes it active).
        if (ds->copy || ds->all || res.started || doctrine_available(state, res.rule, *ds).size() < 2) return std::nullopt;
        const auto n = static_cast<std::uint32_t>(doctrine_options(state, res.rule, *ds).size());
        return PendingDecision{res.rule.side, decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit, n}};
    }
    if (std::holds_alternative<RecordTest>(st)) {
        if (!res.started || res.owed.empty()) return std::nullopt;
        const Unit* u = state.find_unit(res.owed.front());
        if (u == nullptr || is_destroyed(*u)) return std::nullopt;
        // 01.06: the unit's controlling player makes its leadership roll (D-095).
        return PendingDecision{u->side, decision::RollDice{RollKind::RuleTest, u->id}};
    }
    if (const auto* mv = std::get_if<RecordMoveStep>(&st)) {
        // M150 (D-152): a D6" move's roll (its player's, D-095) before the move; the move itself is progress. M160
        // (D-166, M4): none for a Fall Back move or a distance its unit has without one.
        if (mv->up_to.is_fixed() || res.distance || res.started || !res.rule.unit) return std::nullopt;
        const Unit* u = state.find_unit(*res.rule.unit);
        if (u == nullptr || move_step_falls_back(state, *mv, *u) || move_step_fixed_in(state, res, *mv, *u)) {
            return std::nullopt;
        }
        if (mv->fall_back ? fall_back_step_blocked(state, e, *u)
                          : rule_move_problem(state, *u).has_value()) {
            return std::nullopt;
        }
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, *res.rule.unit}};
    }
    if (const auto* d = std::get_if<RecordDestroyModel>(&st)) {
        // M168 (D-174): its player picks the models (one: which; several: how many), then a D6 for each (`on`).
        const Unit* u = destroy_subject(state, res, *d);
        if (u == nullptr) return std::nullopt;
        if (d->counted) {
            // M210 (D-240, LA3): the counted D6s together, then a pick for each success while there is a choice.
            const std::vector<ModelId> c = destroy_candidates(*d, *u);
            if (c.empty() || res.rule.count <= 0) return std::nullopt;
            if (!res.started) return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, u->id}};
            if (res.heal_left <= 0 || !res.doomed.empty() || static_cast<std::size_t>(res.heal_left) >= c.size()) {
                return std::nullopt;
            }
            return PendingDecision{u->side, decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit,
                                                                       static_cast<std::uint32_t>(c.size())}};
        }
        if (!res.started) {
            const std::vector<ModelId> c = destroy_candidates(*d, *u);
            const std::size_t most = d->up_to == 0 ? c.size() : std::min<std::size_t>(c.size(), static_cast<std::size_t>(d->up_to));
            if (c.empty() || (d->up_to == 1 && c.size() == 1) || (d->up_to == 0 && d->on == 0)) return std::nullopt;
            return PendingDecision{u->side, decision::ChooseRuleOption{res.rule.record, res.rule.effect, res.rule.unit,
                                                                       static_cast<std::uint32_t>(d->up_to == 1 ? c.size() : most)}};
        }
        if (d->on != 0 && res.faces.empty() && !res.doomed.empty()) {
            return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, u->id}};
        }
        return std::nullopt;
    }
    if (const auto* roll = std::get_if<RecordRollStep>(&st); roll != nullptr && roll->option_dice != 0) {
        // M168 (D-174): a roll of options: its dice (the rule's player's, D-095), the Warlord's re-roll of some of them
        // (a choice: keep them, or re-roll these), the dice re-rolled; then progress makes the options hold.
        const std::optional<UnitId> u = option_roll_unit(state, res);
        if (!u) return std::nullopt;
        if (res.faces.empty() || res.reroll.value_or(0) != 0) {
            return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, *u}};
        }
        if (!res.reroll && !roll->reroll_if_warlord.empty() &&
            warlord_has_keyword(state, res.rule.side, roll->reroll_if_warlord)) {
            return PendingDecision{res.rule.side, decision::ChooseRuleOption{res.rule.record, res.rule.effect,
                                                                             res.rule.unit, 1u << roll->option_dice}};
        }
        return std::nullopt;
    }
    if (const auto* roll = std::get_if<RecordRollStep>(&st)) {
        if (res.row || res.success) return std::nullopt;  // M149 (D-151): the row's (or success's) mortal wounds: progress
        if (roll->units != RecordUnits::Subject) {
            // M159 (D-165, K2): one D6 for each unit owed, in order (the rule's player's, D-095).
            if (!res.started || res.owed.empty() || !on_battlefield(state, res.owed.front())) return std::nullopt;
            return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, res.owed.front()}};
        }
        // M181 (D-198, F9): "if this model was destroyed by those attacks": rolled for with its unit gone.
        const bool killed = e.trigger && e.trigger->destroyed_self;
        if (res.rule.unit && !killed && !on_battlefield(state, *res.rule.unit) &&
            !heard_anywhere(state, e, res.rule.unit)) {
            return std::nullopt;
        }
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, res.rule.unit.value()}};
    }
    if (std::holds_alternative<RecordPool>(st)) {
        // M159 (D-165, K1): a pool's D6s for each unit owed (the rule's player's, D-095).
        if (!res.started || res.owed.empty() || !on_battlefield(state, res.owed.front())) return std::nullopt;
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, res.owed.front()}};
    }
    // M168b (D-175): the long tail's steps.
    if (std::holds_alternative<RecordPlaceUnit>(st)) return place_unit_decision(state);
    if (std::holds_alternative<RecordPlaceMarker>(st)) return place_marker_decision(state);
    if (std::holds_alternative<RecordDetonate>(st)) return detonate_decision(state);
    if (std::holds_alternative<RecordAddModels>(st)) return add_models_decision(state);
    if (const auto* deny = std::get_if<RecordDenyArrival>(&st); deny != nullptr && deny->on != 0) {
        if (res.faces.empty() && res.rule.about && on_battlefield(state, *res.rule.about)) {
            return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, *res.rule.about}};
        }
        return std::nullopt;
    }
    if (std::holds_alternative<RecordHeal>(st)) return heal_decision(state);  // M149 (D-151)
    if (std::holds_alternative<RecordRedeploy>(st)) return redeploy_decision(state);  // M150 (D-152)
    return std::nullopt;  // mortal wounds' units and CP: progress
}

// M176 (D-192, F5): the units a select step selects (a SelectRuleTargets' answer, or every candidate of "count": "all").
void select_rule_units(GameState& state, Side side, const std::vector<UnitId>& units, Events& events);
// M188 (D-214, SM1): the model a select_model step selects (its ChooseRuleOption's answer `option`, or its one candidate).
void select_rule_model(GameState& state, Side side, std::pair<UnitId, ModelId> pick, std::uint32_t option,
                       Events& events);
// M188 (D-214, RP1, RP3): an activate step's units activate their definitions.
void activate_progress(GameState& state, const RuleResolution& res, const RecordActivate& act);

void triggered_rule_progress(GameState& state, Events& events) {
    FlowState& f = state.flow;
    if (!f.rule_running) {
        const auto next = next_queued(f);  // the rules queued after one that waits for a shooting, then the shooting
        if (next != f.rule_queue.end()) {
            QueuedRule q = *next;
            f.rule_queue.erase(next);
            if (q.offer) {
                open_offer_window(state, std::move(*q.offer));
            } else {
                start_rule(state, q.rule, events);
            }
            return;
        }
        if (f.deferred_shooting) resume_shooting(state, events);
        return;
    }
    RuleResolution& res = *f.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    if (res.wounded) {  // the unit left the battlefield before its mortal wounds
        res.wounded.reset();
        res.mortal_wounds = 0;
        res.mortal_rolled = false;
        return;
    }
    if (res.step >= e.steps.size()) {
        finish_rule(state, events);
        return;
    }
    if (step_skipped(state, res, e)) {  // M158 (D-164): its condition doesn't hold
        next_step(res);
        return;
    }
    const RecordStep& st = e.steps[res.step];
    if (const auto* test = std::get_if<RecordTest>(&st)) {
        if (!res.started) {
            res.owed = units_of(state, test->units, test->filter, res, test->from);
            // 01.06: a unit without an Ld characteristic makes no leadership roll (own decision: it is not tested).
            std::erase_if(res.owed, [&state](UnitId u) { return !leadership_target(state, *state.find_unit(u)); });
            // M159 (D-165, T8): a unit an 08.03 battle_shock_step block tested this phase takes no other Battle-shock
            // test.
            if (test->battle_shock) {
                std::erase_if(res.owed, [&state](UnitId u) {
                    return state.find_unit(u)->phase_flags.no_other_battle_shock_tests;
                });
            }
            res.started = true;
        } else if (res.owed.empty()) {
            next_step(res);
        } else {
            res.owed.erase(res.owed.begin());  // the unit left the battlefield before its test
        }
        return;
    }
    if (const auto* mw = std::get_if<RecordMortalWounds>(&st)) {
        if (!res.started) {
            res.owed = units_of(state, mw->units, mw->filter, res, mw->from);  // M159 (D-165): a filter's too
            res.started = true;
            return;
        }
        if (res.owed.empty()) {
            next_step(res);
            return;
        }
        const UnitId u = res.owed.front();
        res.owed.erase(res.owed.begin());
        if (!on_battlefield(state, u)) return;
        res.wounded = u;
        // M168b (D-175): "counted": a retaliation's count (Mortal Thralls' Damage redirected).
        res.mortal_rolled = mw->amount.is_fixed() || mw->counted;
        res.mortal_wounds = mw->counted ? res.rule.count : (res.mortal_rolled ? mw->amount.fixed_value() : 0);
        if (res.mortal_rolled && res.mortal_wounds <= 0) res.wounded.reset();  // none counted: nothing to inflict
        return;
    }
    if (const auto* ds = std::get_if<RecordDoctrineStep>(&st)) {  // M173 (D-180)
        doctrine_step_progress(state, res, *ds, events);
        return;
    }
    if (std::holds_alternative<RecordIssueOrder>(st)) {  // M202 (D-232)
        issue_order_progress(state, res, events);
        return;
    }
    if (const auto* tc = std::get_if<RecordTallyCp>(&st)) {
        // M168 (D-174): the tally its record keeps for its side: N or more gains the CP and is reset.
        for (ActiveRuleEffect& x : state.rule_effects) {
            if (x.record != res.rule.record || x.side != res.rule.side || !keeps_tally(state, x)) continue;
            if (x.wounds >= tc->at_least) {
                x.wounds = 0;
                gain_cp(state, res.rule.side, tc->cp, events);
            }
            break;
        }
        next_step(res);
        return;
    }
    if (std::holds_alternative<RecordSurgeStep>(st)) {
        // M168 (D-174): 21.01: the subject is offered its surge move (21.02's conditions checked as it is offered).
        if (res.rule.unit && on_battlefield(state, *res.rule.unit)) {
            SurgeOffer offer{*res.rule.unit, 0, std::nullopt, std::nullopt};
            offer.record = RuleBlockRef{res.rule.record, res.rule.effect, res.step};
            offer.step = true;
            state.flow.surges.push_back(offer);
            windows_wait_for_rule(state.flow);  // M207 (D-237)
            events.push_back(event::SurgeMoveTriggered{*res.rule.unit, 0, record_name(state, res.rule.record),
                                                       res.rule.about.value_or(*res.rule.unit)});
        }
        next_step(res);
        return;
    }
    // M174 (D-187): a psychic roll, a feature or an objective with nothing to roll for or choose from is skipped (the
    // decisions above otherwise).
    if (std::holds_alternative<RecordPsychicRoll>(st) || std::holds_alternative<RecordSelectFeature>(st) ||
        (std::holds_alternative<RecordSecure>(st) && std::get<RecordSecure>(st).select)) {
        next_step(res);
        return;
    }
    if (const auto* sel = std::get_if<RecordSelect>(&st); sel != nullptr && sel->all) {
        // M176 (D-192, F5): "count": "all": every unit of the filter, without a decision (Skyborne Surveillance).
        select_rule_units(state, res.rule.side, select_candidates(state, res, *sel), events);
        return;
    }
    if (const auto* sm = std::get_if<RecordSelectModel>(&st)) {
        // M188 (D-214, SM1): one model to select: selected (none: nothing is selected, the later steps on no model).
        const auto c = select_model_candidates(state, res.rule, *sm);
        if (c.size() == 1) {
            select_rule_model(state, res.rule.side, c.front(), 0, events);
        } else {
            next_step(res);
        }
        return;
    }
    if (const auto* act = std::get_if<RecordActivate>(&st)) {
        activate_progress(state, res, *act);  // M188 (D-214, RP1, RP3)
        next_step(res);
        return;
    }
    if (std::holds_alternative<RecordFightNext>(st)) {
        // M175 (D-191, F5): "Your unit has Fights First and must be the next unit you select to fight" (15.12's EFFECT).
        if (res.rule.unit && state.find_unit(*res.rule.unit) != nullptr) counteroffensive(state, *res.rule.unit);
        next_step(res);
        return;
    }
    if (std::holds_alternative<RecordKeepHidden>(st)) {
        // M174 (D-187, HD1): "Those attacks do not prevent your unit from being hidden" (13.09): its ranged attacks
        // this turn as they were before those attacks.
        if (Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr) u->ranged_attacks.this_turn = u->ranged_attacks.before;
        next_step(res);
        return;
    }
    if (const auto* os = std::get_if<RecordObjectiveState>(&st)) {
        objective_state_progress(state, res, *os, events);
        next_step(res);
        return;
    }
    if (std::holds_alternative<RecordSecure>(st)) {
        // M161 (D-167, O1): 14.03: the objectives its player controls that the subject unit is within range of.
        const Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
        if (u == nullptr && res.rule.unit && std::get<RecordSecure>(st).from_transport) {
            // M204 (D-234, EM1): "that unit (or any TRANSPORT it is embarked within)" (Bold Leadership).
            if (const EmbarkedUnit* em = find_embarked(state, *res.rule.unit)) u = state.find_unit(em->transport);
        }
        if (u != nullptr && !is_destroyed(*u) && state.mission) {
            for (std::size_t i = 0; i < state.mission->objectives.size(); ++i) {
                ObjectiveArea& area = state.mission->objectives[i];
                if (area.controller != res.rule.side || area.secured_by == res.rule.side) continue;
                if (std::none_of(u->models.begin(), u->models.end(),
                                 [&area](const Model& m) { return model_within_objective(m, area); })) {
                    continue;
                }
                area.secured_by = res.rule.side;
                events.push_back(event::ObjectiveSecured{i, area.name, res.rule.side, u->id, 0,
                                                         record_name(state, res.rule.record)});
            }
        }
        next_step(res);
        return;
    }
    if (const auto* cp = std::get_if<RecordCp>(&st)) {
        gain_cp(state, res.rule.side, cp->amount, events);
        next_step(res);
        return;
    }
    if (const auto* d = std::get_if<RecordDestroyModel>(&st)) {
        destroy_model_progress(state, res, *d, events);
        return;
    }
    if (const auto* roll = std::get_if<RecordRollStep>(&st); roll != nullptr && roll->option_dice != 0) {
        // M168 (D-174): the dice stand: each face's option holds (a duplicate adds nothing), the effect's option the set.
        if (!res.faces.empty()) {
            std::uint32_t set = kOptionSet;
            for (const int face : res.faces) set |= 1u << static_cast<std::uint32_t>(face - 1);
            if (ActiveRuleEffect* entry = entry_of(state, res.rule)) {
                entry->option = set;
                write_core_grants(state, res.rule, e, entry->selected, set);
            }
            res.faces.clear();
            res.reroll.reset();
            events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), res.rule.side, res.rule.unit,
                                                     set, rule_option_label(state, res.rule.record, res.rule.effect, set)});
        }
        next_step(res);
        return;
    }
    if (const auto* roll = std::get_if<RecordRollStep>(&st); roll != nullptr && roll->units != RecordUnits::Subject) {
        // M159 (D-165, K2): a D6 for each unit of the step's units, its mortal wounds on that unit (set at the roll).
        if (!res.started) {
            res.owed = units_of(state, roll->units, roll->filter, res, roll->from);
            res.started = true;
        } else if (res.row || res.success) {
            res.row.reset();  // that unit's mortal wounds are inflicted (or it left the battlefield)
            res.success = false;
        } else if (res.owed.empty()) {
            next_step(res);
        } else {
            res.owed.erase(res.owed.begin());  // the unit left the battlefield before its roll
        }
        return;
    }
    if (const auto* roll = std::get_if<RecordRollStep>(&st); roll != nullptr && (res.row || res.success)) {
        // M149 (D-151): the table row's mortal wounds, unit by unit (06.02), as a mortal_wounds step's. M159 (D-165): or
        // a success's.
        const RecordMortalWounds& mw = current_mortal_wounds(e, res);
        if (!res.started) {
            res.owed = units_of(state, mw.units, mw.filter, res, mw.from);
            res.started = true;
            return;
        }
        if (res.owed.empty()) {
            res.row.reset();
            res.success = false;
            next_step(res);
            return;
        }
        const UnitId u = res.owed.front();
        res.owed.erase(res.owed.begin());
        if (!on_battlefield(state, u)) return;
        res.wounded = u;
        res.mortal_rolled = mw.amount.is_fixed();
        res.mortal_wounds = res.mortal_rolled ? mw.amount.fixed_value() : 0;
        return;
    }
    if (const auto* mv = std::get_if<RecordMoveStep>(&st)) {
        // M150 (D-152): the move, made through the movement sub-machine (triggered_rules_pending waits for it); once
        // made (or when the unit can't make it now: 09.05, app 09.05.01), the next step.
        if (res.started) {
            next_step(res);
            return;
        }
        res.started = true;
        const Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
        if (u == nullptr) return;
        if (mv->fall_back) {
            // M181b (D-199, F3): "this unit can make a fall-back move of up to D6\"" (09.07, its maximum the distance).
            const int inches = move_step_fixed_in(state, res, *mv, *u).value_or(res.distance.value_or(0));
            if (inches > 0 && !fall_back_step_blocked(state, e, *u)) {
                begin_rule_fall_back(state, u->id, events);
                state.flow.move->rule_move_in = inches;
            }
            return;
        }
        if (move_step_falls_back(state, *mv, *u)) {
            // M160 (D-166, M4): "Otherwise, your unit can make a Fall Back move" (of up to M, 09.07).
            // M174b (D-189, MV5): not by a unit that "cannot make a fall-back move".
            if (!record_move_step_problem(state, *u, e) && !record_cannot_fall_back(state, *u)) {
                begin_rule_fall_back(state, u->id, events);
            }
            return;
        }
        if (rule_move_problem(state, *u)) return;
        if (mv->up_to_m) {
            // M175 (D-191, F1): a Normal move of up to M (09.05).
            begin_rule_move(state, u->id, 0, false, events);
            state.flow.move->rule_move_in.reset();
            state.flow.move->rule_normal = true;
            return;
        }
        const int inches = move_step_fixed_in(state, res, *mv, *u).value_or(res.distance.value_or(0));
        // M160 (D-166, M4): "must end that move as close as possible to that enemy unit" (the trigger's).
        const std::optional<UnitId> toward = mv->toward_trigger ? res.rule.about : std::nullopt;
        if (inches > 0) {
            begin_rule_move(state, u->id, inches, false, events, toward);
            // M174b (D-189, MV2): "and must end that move within range of an objective".
            if (mv->end_in_objective_range) state.flow.move->end_in_objective_range = true;
        }
        return;
    }
    if (const auto* pool = std::get_if<RecordPool>(&st)) {
        // M159 (D-165, K1): each unit owed its pool, in order (its mortal wounds set at the roll).
        if (!res.started) {
            RecordUnitFilter none;
            res.owed = units_of(state, pool->units, none, res);
            res.started = true;
        } else if (res.owed.empty()) {
            next_step(res);
        } else {
            res.owed.erase(res.owed.begin());  // the unit left the battlefield before its roll
        }
        return;
    }
    if (const auto* out = std::get_if<RecordToReserves>(&st)) {
        // M160 (D-166, R1): "remove it from the battlefield and place it into Strategic Reserves" (20.02).
        RecordUnitFilter none;
        const std::string name = record_name(state, res.rule.record);
        for (const UnitId id : units_of(state, out->units, none, res)) remove_into_reserves(state, id, name, events);
        next_step(res);
        return;
    }
    if (const auto* end = std::get_if<RecordEndBattleShock>(&st)) {
        // M159 (D-165, C2): "that unit is no longer Battle-shocked" (01.07).
        RecordUnitFilter none;
        for (const UnitId id : units_of(state, end->units, none, res)) {
            Unit* u = state.find_unit(id);
            if (u == nullptr || !u->battle_shocked) continue;
            u->battle_shocked = false;
            events.push_back(event::BattleShockEnded{id});
        }
        next_step(res);
        return;
    }
    // M168b (D-175): the long tail's steps.
    if (place_unit_progress(state, events)) return;
    if (place_marker_progress(state)) return;
    if (detonate_progress(state, events)) return;
    if (add_models_progress(state, events)) return;
    if (long_tail_step(state, res, st, events)) return;
    if (heal_progress(state, events)) return;  // M149 (D-151)
    if (redeploy_progress(state)) return;     // M150 (D-152)
    if (std::holds_alternative<RecordChoose>(st)) {
        // M151 (D-153): the option chosen for an earlier target of the same stratagem holds for this one too. M161
        // (D-167, G6): a rider's "select both abilities": every option.
        // M181 (D-198, F10): a choice of one option kept under its name is that option.
        const auto& ch = std::get<RecordChoose>(st);
        const std::optional<std::uint32_t> shared =
            every_option_rider(state, res.rule) ? std::optional<std::uint32_t>(kEveryOption)
            : ch.options == 1 && !ch.objectives ? std::optional<std::uint32_t>(0)
                                                 : shared_option(state, res.rule);
        ActiveRuleEffect* x = entry_of(state, res.rule);
        if (shared && x != nullptr && (!res.rule.unit || on_battlefield(state, *res.rule.unit))) {
            x->option = *shared;
            write_core_grants(state, res.rule, effect_of(state, res.rule), x->selected, *shared);  // M158 (D-164)
            events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), res.rule.side, res.rule.unit,
                                                     *shared,
                                                     rule_option_label(state, res.rule.record, res.rule.effect, *shared)});
        }
    }
    next_step(res);  // a selection with no candidates, or a choice whose subject is gone
}

void mark_targeted(GameState& state, const std::vector<WeaponSelection>& selections) {
    for (const WeaponSelection& s : selections) {
        if (Unit* u = state.find_unit(s.target)) u->phase_flags.targeted = true;
    }
}

void arm_rule_effects(GameState& state, RuleLifetime lifetime, Side side) {
    for (ActiveRuleEffect& x : state.rule_effects) {
        if (x.until != lifetime) continue;
        // "your next Fight phase": its player's; "your opponent's next turn": the other player's.
        // M174 (D-187, DU1): "your opponent's next Movement phase": the other player's too.
        const bool opponents = lifetime == RuleLifetime::UntilEndOfOpponentsNextTurn ||
                               lifetime == RuleLifetime::UntilEndOfOpponentsNextMovementPhase;
        if (opponents == (x.side != side)) x.armed = true;
    }
}

void end_unit_rule_effects(GameState& state, RuleLifetime lifetime, UnitId unit) {
    for (const Side side : {Side::A, Side::B}) end_rule_effects(state, lifetime, side, unit);
}

void end_rule_effects(GameState& state, RuleLifetime lifetime, Side side, std::optional<UnitId> only) {
    if (state.rule_effects.empty()) return;
    const auto ends = [lifetime, side, only](const ActiveRuleEffect& x) {
        if (x.until != lifetime || (only && x.unit != only)) return false;
        switch (lifetime) {
            // M158 (D-164): "until the start of your next ...": that player's; "until the end of your next Fight
            // phase" / "of your opponent's next turn": once it has started (armed).
            case RuleLifetime::UntilYourNextCommandPhase:
            case RuleLifetime::UntilYourNextTurn:
            case RuleLifetime::UntilYourNextMovementPhase:
            case RuleLifetime::UntilYourNextShootingPhase: return x.side == side;
            case RuleLifetime::UntilEndOfYourNextFightPhase: return x.armed && x.side == side;
            case RuleLifetime::UntilEndOfOpponentsNextTurn: return x.armed && x.side != side;
            case RuleLifetime::UntilEndOfOpponentsNextMovementPhase: return x.armed && x.side != side;  // M174 (D-187)
            default: return true;
        }
    };
    std::vector<ActiveRuleEffect> ended;
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (ends(x)) ended.push_back(x);
    }
    std::erase_if(state.rule_effects, ends);
    strip_ended_grants(state, ended);
    // M168b (D-175): a copy_abilities effect's lent abilities end with it (Soul Link).
    for (const ActiveRuleEffect& x : ended) {
        if (x.record >= state.army_rules->records.size() || x.effect >= state.army_rules->records[x.record].effects.size()) {
            continue;
        }
        const std::vector<RecordStep>& steps = state.army_rules->records[x.record].effects[x.effect].steps;
        if (std::any_of(steps.begin(), steps.end(),
                        [](const RecordStep& st) { return std::holds_alternative<RecordCopyAbilities>(st); })) {
            restore_abilities(state, x.record, x.unit, nullptr);
        }
    }
}

// M149 (D-151): the core abilities an ended effect granted (Rapid Regeneration's Feel No Pain) end with it, unless an
// entry of the same record still holds for the unit. M158 (D-164): a "selected" effect's, for its selected units.
void strip_ended_grants(GameState& state, const std::vector<ActiveRuleEffect>& ended) {
    if (!state.army_rules) return;
    const auto effect_of_entry = [&state](const ActiveRuleEffect& y) -> const RecordEffect* {
        if (y.record >= state.army_rules->records.size() || y.effect >= state.army_rules->records[y.record].effects.size()) {
            return nullptr;
        }
        return &state.army_rules->records[y.record].effects[y.effect];
    };
    // A "selected" effect's grants are its selected units' (not its source unit's).
    const auto holds_for = [](const ActiveRuleEffect& y, const RecordEffect& e, UnitId id) {
        if (e.who == RecordWho::Selected) return std::find(y.selected.begin(), y.selected.end(), id) != y.selected.end();
        return y.unit == id;
    };
    // Whether an entry still in force grants that core ability to that model (write_core_grants's grants: its blocks of
    // no option or of its chosen one, its source models, the effect's "models").
    const auto still_granted = [&](std::uint32_t record, const Unit& u, const Model& m, const AbilityText& ability) {
        return std::any_of(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& y) {
            const RecordEffect* e = y.record == record ? effect_of_entry(y) : nullptr;
            if (e == nullptr || !holds_for(y, *e, u.id)) return false;
            if (e->who != RecordWho::Selected && !y.models.empty() && !contains(y.models, m.id)) return false;
            if (e->models && !record_model_matches(*e->models, u, m)) return false;
            for (std::size_t bi = 0; bi < e->blocks.size(); ++bi) {
                const auto* g = std::get_if<RecordGrant>(&e->blocks[bi]);
                if (g == nullptr || !g->core_ability || *g->core_ability != ability) continue;
                const std::uint32_t o = bi < e->block_option.size() ? e->block_option[bi] : 0;
                // M181b (D-199, F5): or a set of options holding this one, as write_core_grants writes it.
                if (o == 0 || (y.option && (o == *y.option + 1 || option_set_holds(*y.option, o - 1)))) return true;
            }
            return false;
        });
    };
    for (const ActiveRuleEffect& x : ended) {
        const RecordEffect* e = effect_of_entry(x);
        if (e == nullptr) continue;
        std::vector<UnitId> subjects;
        if (e->who == RecordWho::Selected) {
            subjects = x.selected;
        } else if (x.unit) {
            subjects.push_back(*x.unit);
        }
        for (const UnitId id : subjects) {
            Unit* u = find_any_unit(state, id);
            if (u == nullptr) continue;
            // M158 (D-164): each grant ends unless an entry still in force grants it to that model.
            // M165 (D-171): a stratagem's keyword for a while (Adaptive Optimisation) ends with its entry too, unless
            // another entry of it still in force grants it (a stratagem record has no passive grants).
            // M168b (D-175): a triggered effect's keyword too (Soul Link's PSYKER until its next Command phase).
            const bool keywords = state.army_rules->records[x.record].stratagem.has_value() || e->trigger.has_value();
            const auto keyword_still = [&](const Unit& su, const std::string& k) {
                return std::any_of(state.rule_effects.begin(), state.rule_effects.end(), [&](const ActiveRuleEffect& y) {
                    const RecordEffect* ye = y.record == x.record ? effect_of_entry(y) : nullptr;
                    if (ye == nullptr || !holds_for(y, *ye, su.id)) return false;
                    return std::any_of(ye->blocks.begin(), ye->blocks.end(), [&](const RecordBlock& b) {
                        const auto* g = std::get_if<RecordGrant>(&b);
                        return g != nullptr && g->keyword == k;
                    });
                });
            };
            // Codex on PR 125 (D-174): only a grant the ended entry's effect writes ends with it; another effect's of the
            // same record stays (Singular Purpose's passive Feel No Pain, when Protean Purpose replaces its choice).
            const auto from_ended_effect = [&](const GrantedRule& g) {
                if (g.effect && *g.effect != x.effect) return false;
                return std::any_of(e->blocks.begin(), e->blocks.end(), [&g](const RecordBlock& b) {
                    const auto* gr = std::get_if<RecordGrant>(&b);
                    if (gr == nullptr) return false;
                    return g.ability ? gr->core_ability == g.ability : !g.keyword.empty() && gr->keyword == g.keyword;
                });
            };
            const auto strip = [&](Model& m) {
                std::erase_if(m.granted, [&](const GrantedRule& g) {
                    if (g.record != x.record || !from_ended_effect(g)) return false;
                    if (g.ability) return !still_granted(x.record, *u, m, *g.ability);
                    return keywords && !g.keyword.empty() && !keyword_still(*u, g.keyword);
                });
            };
            for (Model& m : u->models) strip(m);
            for (Model& m : u->destroyed_models) strip(m);
        }
    }
}

std::vector<TriggeredRule> triggered_options(const GameState& state, Side side, const StratagemWindow& w) {
    std::vector<TriggeredRule> out;
    for (const TriggeredRule& r : w.triggered) {
        if (r.side == side && usable(state, r)) out.push_back(r);
    }
    return out;
}

std::optional<std::string> triggered_use_problem(const GameState& state, Side side, const StratagemWindow& w,
                                                 const action::UseRule& a) {
    if (!state.army_rules || a.record >= state.army_rules->records.size() ||
        a.effect >= state.army_rules->records[a.record].effects.size()) {
        return std::string("D-150: no such rule");
    }
    const std::string name = record_name(state, a.record);
    const auto it = std::find_if(w.triggered.begin(), w.triggered.end(), [&a](const TriggeredRule& r) {
        return r.record == a.record && r.effect == a.effect && r.unit == a.unit;
    });
    if (it == w.triggered.end()) {
        return "D-150: " + name + " is not triggered now" +
               (a.unit ? " for " + unit_label(*a.unit) : std::string()) + " (01.03.02: a rule is used when it triggers)";
    }
    if (it->side != side) return "D-150: " + name + " is " + side_label(it->side) + "'s rule (app 01.03.01)";
    // M174 (D-187, TK1): a token set up for its unit wherever the unit is (Strategic Reserves too). M174b (D-189): a
    // rule of a unit embarked within a TRANSPORT on the battlefield ("if": {"embarked": true}).
    // M181 (D-198, F9): "if this model was destroyed by those attacks": its unit may be gone.
    // M181b (D-199, F4): a rule that sets its own unit up from Strategic Reserves (Miraculous Savior) while it is there.
    const RecordEffect& used = effect_of(state, *it);
    if (it->unit && !on_battlefield(state, *it->unit) &&
        !((places_own_marker(used) || places_own_unit(used)) && usable(state, *it)) &&
        !(used.trigger && used.trigger->embarked && embarked_on_battlefield(state, *it->unit)) &&
        !(used.trigger && used.trigger->destroyed_self) &&
        !(state.army_rules && orders_in_play(*state.army_rules) && embarked_officer(state, used, *it->unit))) {  // D-232
        return "D-150: " + unit_label(*it->unit) + " is no longer on the battlefield";
    }
    if (limit_spent(state, *it)) {
        return "D-150: " + name + " can be used " + std::string(limit_words(effect_of(state, *it).limit)) +
               " (app 01.03.01), and " + side_label(side) + " has used it";
    }
    // M174 (D-187, PS1): a psychic ability whose level would take its unit past its psyker level this battle round.
    if (psychic_spent(state, *it)) {
        return "D-187: " + name + " would take " + unit_label(*it->unit) +
               "'s psychic levels this battle round past its psyker level";
    }
    if (!a.dice.empty() || a.block != 0) return "D-150: a triggered rule's use names no dice or block";
    return std::nullopt;
}

void use_triggered_rule(GameState& state, Side side, const action::UseRule& a, Events& events) {
    StratagemWindow& w = *state.flow.window;
    const auto it = std::find_if(w.triggered.begin(), w.triggered.end(), [&a](const TriggeredRule& r) {
        return r.record == a.record && r.effect == a.effect && r.unit == a.unit;
    });
    const TriggeredRule r = *it;
    w.triggered.erase(it);
    if (w.timing == WindowTiming::AttackAllocated) {
        // Resilient Organism: the attack's D is 0 (app 02.02.01: set to 0, final); the window goes on.
        const RecordEffect& e = effect_of(state, r);
        if (e.limit != RuleLimit::None) state.rule_uses.push_back(use_of(state, r));
        events.push_back(event::RuleUsed{record_name(state, r.record), side, r.unit});
        if (e.allocated_grant) {
            // M168 (D-174, Codex on PR 125): from this attack on, not for those allocated before it in the batch.
            state.flow.attack.value().current.value().allocated_grants.push_back(AllocatedGrant{r.record, w.batch});
            begin_effect(state, r, e);  // M168 (D-174): Null Nodules' Feel No Pain, for this attack's damage on
            return;
        }
        state.flow.attack.value().current.value().zero_damage = w.batch;
        return;
    }
    // The window is set aside while the rule is resolved, then opens again (with what it still offers).
    StratagemWindow set_aside = std::move(w);
    state.flow.window.reset();
    state.flow.rule_queue.insert(state.flow.rule_queue.begin(), QueuedRule{std::move(set_aside), {}});
    start_rule(state, r, events);
}

namespace {

// M159 (D-165): whether an effect's steps read the unit its trigger is about ("trigger"; a stratagem's: the enemy unit
// its WHEN names, the window's unit).
bool reads_about(const RecordEffect& e) {
    const auto about = [](RecordUnits u, RecordFrom f) { return u == RecordUnits::Trigger || f == RecordFrom::Trigger; };
    const auto mw = [&about](const std::optional<RecordMortalWounds>& m) { return m && about(m->units, m->from); };
    return std::any_of(e.steps.begin(), e.steps.end(), [&](const RecordStep& st) {
        return std::visit(
            [&](const auto& x) {
                using T = std::decay_t<decltype(x)>;
                if constexpr (std::is_same_v<T, RecordTest> || std::is_same_v<T, RecordMortalWounds>) {
                    return about(x.units, x.from);
                } else if constexpr (std::is_same_v<T, RecordSelect>) {
                    return x.from == RecordFrom::Trigger;
                } else if constexpr (std::is_same_v<T, RecordRollStep>) {
                    return about(x.units, x.from) || mw(x.success) || x.success_stationary ||
                           std::any_of(x.table.begin(), x.table.end(), [&mw](const RecordTableRow& r) { return mw(r.mortal_wounds); });
                } else if constexpr (std::is_same_v<T, RecordPool> || std::is_same_v<T, RecordEndBattleShock> ||
                                     std::is_same_v<T, RecordToReserves>) {
                    return x.units == RecordUnits::Trigger;
                } else if constexpr (std::is_same_v<T, RecordMoveStep>) {
                    return x.toward_trigger;  // M160 (D-166, M4)
                } else if constexpr (std::is_same_v<T, RecordEmbarkStep>) {
                    return x.new_charge_targets;  // M204 (D-234, EM1): "that enemy unit can then select new charge targets"
                } else if constexpr (std::is_same_v<T, RecordShootStep>) {
                    return true;  // D-175: "it must target only that enemy unit" (D-189: a stratagem's too; Codex on PR 150)
                } else {
                    return false;
                }
            },
            st);
    });
}

}  // namespace

bool start_faction_stratagem(GameState& state, Side side, Stratagem s, const std::vector<UnitId>& targets,
                             std::optional<StratagemWindow> set_aside, Events&, std::optional<ModelId> model) {
    const std::uint32_t ri = stratagem_record(s).value();
    const RuleRecord& rec = state.army_rules->records.at(ri);
    // M168 (D-174): the Deadly Demise whose moment it is is resolved without its D6 (Detonator, Corrosive Viscera).
    const bool automatic = std::any_of(rec.effects.begin(), rec.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), [](const RecordBlock& b) {
            const auto* d = std::get_if<RecordDeadlyDemise>(&b);
            return d != nullptr && d->automatic;
        });
    });
    if (automatic && !state.flow.deadly_demises.empty() && !state.flow.deadly_demises.front().roll) {
        state.flow.deadly_demises.front().automatic = true;
    }
    // M204 (D-234, DD1): "on a N+ instead" for its TARGET's Deadly Demises not yet rolled (DISHARMONISATION CASCADE at
    // its deadly_demise moment; SPITEFUL DEMISE at a destroyed one), with the block's modifiers for the unit.
    for (const RecordEffect& e : rec.effects) {
        for (const RecordBlock& b : e.blocks) {
            const auto* d = std::get_if<RecordDeadlyDemise>(&b);
            if (d == nullptr || d->automatic) continue;
            for (DeadlyDemiseInProgress& dd : state.flow.deadly_demises) {
                if (dd.roll || std::find(targets.begin(), targets.end(), dd.unit) == targets.end()) continue;
                const Unit* u = find_unit_anywhere(state, dd.unit);
                int add = 0;
                for (const RecordFightOnDeathModifier& m : d->modifiers) {
                    if (u != nullptr && record_unit_matches(state, m.unit_if, side, *u)) add += m.add;
                }
                dd.need = std::min(dd.need, std::max(2, d->on - add));
            }
        }
    }
    std::vector<QueuedRule> q;
    for (const UnitId t : targets) {
        // M165 (D-171): a TARGET in Strategic Reserves (Seeded Broods) is no unit on the battlefield.
        const Unit* u = state.find_unit(t);
        if (u == nullptr) u = find_in_reserves(state, t);
        for (std::uint32_t ei = 0; ei < rec.effects.size(); ++ei) {
            const RecordEffect& e = rec.effects[ei];
            // App 02.03.01: the improved effect holds only where its condition does (read as the stratagem is used).
            if (!e.if_in_aura.empty() && (u == nullptr || !in_rule_aura(state, side, e.if_in_aura, *u))) continue;
            TriggeredRule r{ri, ei, side, t, {}, {}};
            if (model) r.models = {*model};  // M168 (D-174, Codex on PR 125): the TARGET model's (19.04)
            // M159 (D-165): its steps' "trigger" is the enemy unit its WHEN names (the window's unit).
            if (set_aside && set_aside->unit && reads_about(e)) r.about = set_aside->unit;
            if (set_aside) r.candidates = set_aside->hit;  // M165 (D-171): a has_shot WHEN's units hit, for a "hit" select
            if (e.retaliation) continue;  // M168 (D-174): run once an attacking unit's attacks are resolved
            if (e.reaction) continue;     // M174 (D-187, OB1): heard while its objective state is in force
            if (e.lasting) {              // M208 (D-238): heard for this TARGET until its "for" ends
                state.rule_effects.push_back(ActiveRuleEffect{ri, ei, side, t, {}, std::nullopt, {}, {}, e.lifetime});
                continue;
            }
            // M203 (D-233, ST3): "steps": "once": the steps are the first target's; the others' blocks hold from now.
            if (e.steps.empty() || (e.steps_once && t != targets.front())) {
                begin_effect(state, r, e);  // its blocks hold from now (app 01.02.02)
                continue;
            }
            q.push_back(QueuedRule{std::nullopt, r});
        }
    }
    if (q.empty()) return false;
    if (set_aside) q.push_back(QueuedRule{std::move(set_aside), {}});
    state.flow.rule_queue.insert(state.flow.rule_queue.begin(), q.begin(), q.end());
    return true;
}

void make_rule_roll(GameState& state, RollKind roll, DiceSource& dice, Events& events) {
    RuleResolution& res = running(state);
    const RecordEffect& e = effect_of(state, res.rule);
    const std::string name = record_name(state, res.rule.record);
    switch (roll) {
        case RollKind::RuleTest: {
            const RecordTest& test = std::get<RecordTest>(e.steps.at(res.step));
            const UnitId id = res.owed.at(0);
            res.owed.erase(res.owed.begin());
            Unit& u = *find_any_unit(state, id);
            // 01.06 / app 01.06.01 (a Leadership test is a leadership roll), 01.07 / app 01.07.02 (a Battle-shock test
            // is a battle-shock roll: 3D6 where Synapse changes it); the modifiers through D-147's pipeline.
            LeadershipRoll lr;
            lr.roll = roll_2d6(dice);
            if (test.battle_shock && battle_shock_dice(state, u) == 3) lr.third_die = dice.roll_d6();
            std::vector<Modifier> mods = test_modifiers(state, res, test, u);
            // M158 (D-164): the tested unit's own records' modifiers of its tests (an enemy aura's too: W2).
            for (const Modifier& m : record_test_modifiers(state, u, test.battle_shock)) mods.push_back(m);
            // M161 (D-167, G6): the riders on this rule for the tested unit: a modifier, a failed test re-rolled (own
            // decision: always, whole, app 01.05.02: it can only help), or the test passed automatically (own
            // decision: its dice are still rolled and shown).
            std::vector<RecordRider> riders =
                records_in_play(state) ? record_riders(state, u, res.rule.record) : std::vector<RecordRider>{};
            // M166 (D-172): the riders on the rule its army used (Psychic Terror), on each test it makes.
            if (records_in_play(state)) {
                for (const RecordRider& x : army_riders(state, res.rule.side, res.rule.record)) riders.push_back(x);
            }
            for (const RecordRider& x : riders) {
                if (x.test_add == 0) continue;
                Modifier m;
                m.op = x.test_add > 0 ? ModifierOp::Add : ModifierOp::Subtract;
                m.amount = DiceExpr::fixed(std::abs(x.test_add));
                m.source.record = res.rule.record;
                mods.push_back(m);
            }
            lr.modifier = roll_modifiers(ModifiedValue::BattleShockRoll, mods).applied_net(ModifiedValue::BattleShockRoll);
            lr.target = leadership_target(state, u).value();
            lr.success = lr.total() >= lr.target;
            const auto has_rider = [&riders](bool RecordRider::*flag) {
                return std::any_of(riders.begin(), riders.end(), [flag](const RecordRider& x) { return x.*flag; });
            };
            // M164 (D-170): or a record's re-roll of the tested unit's Leadership tests (Codex on PR 121: or of its
            // Battle-shock tests, for a rule's Battle-shock test).
            if (!lr.success &&
                (has_rider(&RecordRider::test_reroll) || record_leadership_reroll(state, u, test.battle_shock))) {
                lr.roll = roll_2d6(dice);
                if (lr.third_die) lr.third_die = dice.roll_d6();
                lr.success = lr.total() >= lr.target;
            }
            if (has_rider(&RecordRider::test_passed)) lr.success = true;
            const bool shocked = test.battle_shock && !lr.success;
            events.push_back(event::RuleTestTaken{name, id, test.battle_shock, lr, shocked});
            res.test_passed = lr.success;  // M159 (D-165): its "if_test" gates and a rule_used trigger's "passed"
            res.test_result = lr.total();
            // M163 (D-169): the blocks gated by a passed test hold from now (the entry's option 1).
            // M165 (D-171): or those gated by a failed one.
            if ((e.block_if_passed && lr.success) || (e.block_if_failed && !lr.success)) {
                if (ActiveRuleEffect* x = entry_of(state, res.rule)) x->option = 0;
            }
            if (shocked) {
                u.battle_shocked = true;  // 01.07
                action_after_battle_shock(state, u, events);  // M108 (D-110): 01.07
            }
            // M159 (D-165, T10): once the test's outcome is applied (its rules read the unit battle-shocked).
            test_taken(state, id, test.battle_shock, lr.success, events);
            // M179 (D-196, F4): "if that test is failed, that unit must Remain Stationary instead".
            if (!test.battle_shock && !lr.success && test.fail_stationary) remain_stationary_instead(state, id, events);
            if (!test.battle_shock && !lr.success && test.fail) {
                res.wounded = id;  // 06.02: the failed test's mortal wounds
                res.mortal_rolled = test.fail->amount.is_fixed();
                res.mortal_wounds = res.mortal_rolled ? test.fail->amount.fixed_value() : 0;
            }
            return;
        }
        case RollKind::RuleMortalWounds: {
            const RecordMortalWounds& m = current_mortal_wounds(e, res);
            const CharacteristicRoll r = roll_characteristic(dice, m.amount);
            res.mortal_wounds = r.value;
            res.mortal_rolled = true;
            events.push_back(event::RuleDiceRolled{name, res.rule.side, res.wounded, r.dice, r.value, 0, false});
            return;
        }
        case RollKind::RuleRoll: {
            if (heal_roll_running(state)) {  // M149 (D-151): a heal step's amount
                roll_heal_amount(state, dice, events);
                return;
            }
            // M168b (D-175): the long tail's rolls.
            if (std::holds_alternative<RecordPlaceUnit>(e.steps.at(res.step))) {
                roll_place_unit_models(state, dice, events);
                return;
            }
            if (std::holds_alternative<RecordDetonate>(e.steps.at(res.step))) {
                roll_detonation(state, dice, events);
                return;
            }
            if (const auto* rd = std::get_if<RecordRedeploy>(&e.steps.at(res.step)); rd != nullptr && rd->up_to_dice) {
                // M174 (D-187, CN3): a redeploy's random number of units.
                const CharacteristicRoll r = roll_characteristic(dice, *rd->up_to_dice);
                res.distance = r.value;
                events.push_back(event::RuleDiceRolled{name, res.rule.side, res.rule.unit, r.dice, r.value, 0, false});
                return;
            }
            if (std::holds_alternative<RecordAddModels>(e.steps.at(res.step))) {
                roll_add_models(state, dice, events);
                return;
            }
            if (std::holds_alternative<RecordPsychicRoll>(e.steps.at(res.step))) {
                // M174 (D-187, PS1): "make a psychic roll for this unit by rolling one D6: on a 1, this unit is
                // battle-shocked" (01.07); the ability's effect follows either way.
                const int face = dice.roll_d6();
                events.push_back(event::RuleDiceRolled{name, res.rule.side, res.rule.unit, {face}, 0, 2, face != 1});
                Unit* u = res.rule.unit ? state.find_unit(*res.rule.unit) : nullptr;
                if (face == 1 && u != nullptr && !u->battle_shocked) {
                    u->battle_shocked = true;                      // 01.07
                    action_after_battle_shock(state, *u, events);  // M108 (D-110): an action it performs ends
                }
                next_step(res);
                return;
            }
            if (const auto* deny = std::get_if<RecordDenyArrival>(&e.steps.at(res.step))) {
                const int face = dice.roll_d6();
                res.faces = {face};
                events.push_back(event::RuleDiceRolled{name, res.rule.side, res.rule.about, {face}, 0, deny->on, face >= deny->on});
                return;
            }
            if (const auto* mv = std::get_if<RecordMoveStep>(&e.steps.at(res.step))) {
                // M150 (D-152): a move's "up to D6\"": the distance (app 03.01.04: its maximum).
                const CharacteristicRoll r = roll_characteristic(dice, mv->up_to);
                res.distance = r.value;
                event::RuleDiceRolled rolled{name, res.rule.side, res.rule.unit, r.dice, 0, 0, false};
                rolled.move_in = r.value;
                events.push_back(std::move(rolled));
                return;
            }
            if (const auto* pool = std::get_if<RecordPool>(&e.steps.at(res.step))) {
                // M159 (D-165, K1): the pool's D6s, each success its mortal wounds (rolled for each where random),
                // at most "max_mortal_wounds".
                const UnitId id = res.owed.at(0);
                res.owed.erase(res.owed.begin());
                const int n = pool_dice(state, res, *pool, state.find_unit(id));
                std::vector<int> faces;
                int successes = 0;
                for (int k = 0; k < n; ++k) {
                    faces.push_back(dice.roll_d6());
                    if (faces.back() >= pool->on) ++successes;
                }
                int total = 0;
                for (int k = 0; k < successes; ++k) total += roll_characteristic(dice, pool->mortal_wounds).value;
                if (pool->max_mortal_wounds > 0) total = std::min(total, pool->max_mortal_wounds);
                events.push_back(event::RuleDiceRolled{name, res.rule.side, id, faces, total, pool->on, successes > 0});
                if (total > 0) {
                    res.wounded = id;  // 06.02
                    res.mortal_rolled = true;
                    res.mortal_wounds = total;
                }
                return;
            }
            if (std::holds_alternative<RecordDestroyModel>(e.steps.at(res.step))) {
                // M168 (D-174): a D6 for each model picked. M210 (D-240, LA3): or the counted ones, before the picks.
                const RecordDestroyModel& d = std::get<RecordDestroyModel>(e.steps.at(res.step));
                const std::size_t n = d.counted ? static_cast<std::size_t>(res.rule.count) : res.doomed.size();
                for (std::size_t k = 0; k < n; ++k) res.faces.push_back(dice.roll_d6());
                const int on = d.on;
                const auto successes = std::count_if(res.faces.begin(), res.faces.end(), [on](int f) { return f >= on; });
                events.push_back(event::RuleDiceRolled{name, res.rule.side, res.rule.unit, res.faces, 0, on, successes > 0});
                if (d.counted) {
                    res.heal_left = static_cast<int>(successes);
                    res.started = true;
                }
                return;
            }
            const RecordRollStep& x = std::get<RecordRollStep>(e.steps.at(res.step));
            if (x.option_dice != 0) {
                // M168 (D-174): a roll of options' dice, or the ones its player re-rolls (each once: app 01.05.02).
                if (res.faces.empty()) {
                    for (int k = 0; k < x.option_dice; ++k) res.faces.push_back(dice.roll_d6());
                } else {
                    for (std::size_t k = 0; k < res.faces.size(); ++k) {
                        if ((res.reroll.value_or(0) & (1u << k)) != 0) res.faces[k] = dice.roll_d6();
                    }
                    res.reroll = 0;
                }
                events.push_back(event::RuleDiceRolled{name, res.rule.side, res.rule.unit, res.faces, 0, 0, false});
                return;
            }
            if (x.units != RecordUnits::Subject) {
                // M159 (D-165, K2): the D6 for the unit owed first; a row's or a success's mortal wounds on it.
                const UnitId id = res.owed.at(0);
                res.owed.erase(res.owed.begin());
                const int face = dice.roll_d6();
                const RecordMortalWounds* mw = nullptr;
                event::RuleDiceRolled rolled{name, res.rule.side, id, {face}, 0, x.on, false};
                if (!x.table.empty()) {
                    for (std::uint32_t k = 0; k < x.table.size(); ++k) {
                        if (face >= x.table[k].from && face <= x.table[k].to) res.row = k;
                    }
                    rolled.row = res.row;
                    if (res.row && x.table[*res.row].mortal_wounds) mw = &*x.table[*res.row].mortal_wounds;
                    if (res.row && x.table[*res.row].select && !contains(res.selected, id)) {
                        res.selected.push_back(id);  // M168 (D-174): the row selects the unit rolled for
                    }
                } else {
                    const int modifier = roll_step_modifier(state, res, x);
                    rolled.success = face + modifier >= x.on;
                    rolled.modifier = modifier;
                    // M204 (D-234, AR1): at most N successes (the units it selected so far: Creeping Barrage's).
                    const int most = state.army_rules && state.army_rules->strike_force && x.max_successes_strike_force != 0
                                         ? x.max_successes_strike_force
                                         : x.max_successes;
                    if (most > 0 && static_cast<int>(res.selected.size()) >= most) rolled.success = false;
                    res.success = rolled.success;
                    if (rolled.success && x.success) mw = &*x.success;
                    if (rolled.success && x.success_select && !contains(res.selected, id)) {
                        res.selected.push_back(id);  // M168 (D-174): a success selects the unit rolled for
                        // M208 (D-238): a "selected" effect's blocks hold for the units its successes select (its entry
                        // keeps them, as a select step's), and the core abilities it grants are written into them.
                        ActiveRuleEffect* entry = e.who == RecordWho::Selected ? entry_of(state, res.rule) : nullptr;
                        if (entry != nullptr) {
                            // added to those an earlier use of it selected, still in force (begin_effect)
                            if (!contains(entry->selected, id)) entry->selected.push_back(id);
                            const std::optional<std::uint32_t> option = entry->option;
                            write_core_grants(state, res.rule, e, {id}, std::nullopt);
                            if (option) write_core_grants(state, res.rule, e, {id}, option);
                        }
                    }
                }
                events.push_back(std::move(rolled));
                if (mw == nullptr) {
                    res.row.reset();
                    res.success = false;
                    return;
                }
                res.wounded = id;  // 06.02: on the unit rolled for
                res.mortal_rolled = mw->amount.is_fixed();
                res.mortal_wounds = res.mortal_rolled ? mw->amount.fixed_value() : 0;
                return;
            }
            if (!x.table.empty()) {
                // M149 (D-151): a table's D6 (Fleshy Curse): its row's mortal wounds follow.
                const int face = dice.roll_d6();
                // M181 (D-198, F9): a modified roll reads its row by the modified result (Death Vision of Sanguinius'
                // "+2 to that roll"; own decision: kept within the table's 1-6).
                const int modifier = roll_step_modifier(state, res, x);
                const int result = std::clamp(face + modifier, 1, 6);
                for (std::uint32_t k = 0; k < x.table.size(); ++k) {
                    if (result >= x.table[k].from && result <= x.table[k].to) res.row = k;
                }
                event::RuleDiceRolled rolled{name, res.rule.side, res.rule.unit, {face}, 0, 0, false};
                rolled.modifier = modifier;
                rolled.row = res.row;
                events.push_back(std::move(rolled));
                res.started = false;
                res.owed.clear();
                if (res.row && x.table[*res.row].option != 0) {
                    // M159 (D-165, K6): the row's blocks hold from now (the effect's option, as a choice's).
                    const std::uint32_t option = x.table[*res.row].option - 1;
                    if (ActiveRuleEffect* entry = entry_of(state, res.rule)) {
                        entry->option = option;
                        write_core_grants(state, res.rule, e, entry->selected, option);
                    }
                }
                if (res.row && !x.table[*res.row].mortal_wounds) res.row.reset();  // M159: a row of blocks, or nothing
                if (!res.row) next_step(res);
                return;
            }
            const int face = dice.roll_d6();
            const int modifier = roll_step_modifier(state, res, x);  // M158 (D-164, C10)
            const bool success = face + modifier >= x.on;
            event::RuleDiceRolled rolled{name, res.rule.side, res.rule.unit, {face}, 0, x.on, success};
            rolled.modifier = modifier;
            events.push_back(std::move(rolled));
            if (success && x.success) {
                // M159 (D-165, K2): the success's mortal wounds, unit by unit (progress).
                res.success = true;
                res.started = false;
                res.owed.clear();
                return;
            }
            if (success && x.success_stationary && res.rule.about) remain_stationary_instead(state, *res.rule.about, events);
            if (success) gain_cp(state, res.rule.side, x.cp, events);
            next_step(res);
            return;
        }
        default:
            break;
    }
    throw std::logic_error("D-150: not a triggered rule's roll");
}

void describe_rule_roll(const GameState& state, RollDiceInfo& info) {
    if (!state.flow.rule_running) return;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = effect_of(state, res.rule);
    info.rule = record_name(state, res.rule.record);
    switch (info.roll) {
        case RollKind::RuleTest: {
            const RecordTest& test = std::get<RecordTest>(e.steps.at(res.step));
            info.battle_shock_test = test.battle_shock;
            const Unit* u = find_unit_anywhere(state, info.unit);
            info.dice = test.battle_shock && u != nullptr ? battle_shock_dice(state, *u) : 2;
            info.expression = std::to_string(info.dice) + "D6";
            if (u != nullptr) info.need = leadership_target(state, *u);
            return;
        }
        case RollKind::RuleMortalWounds: {
            const DiceExpr& amount = current_mortal_wounds(e, res).amount;
            info.dice = amount.num_dice;
            info.expression = to_string(amount);
            return;
        }
        case RollKind::RuleRoll:
            if (heal_roll_running(state)) {  // M149 (D-151)
                describe_heal_roll(state, info);
                return;
            }
            if (const auto* mv = std::get_if<RecordMoveStep>(&e.steps.at(res.step))) {  // M150 (D-152)
                info.dice = mv->up_to.num_dice;
                info.expression = to_string(mv->up_to);
                return;
            }
            if (const auto* pool = std::get_if<RecordPool>(&e.steps.at(res.step))) {  // M159 (D-165)
                info.dice = pool_dice(state, res, *pool, state.find_unit(info.unit));
                info.expression = std::to_string(info.dice) + "D6";
                info.need = pool->on;
                return;
            }
            if (const auto* p = std::get_if<RecordPlaceUnit>(&e.steps.at(res.step))) {  // M168b (D-175)
                info.dice = p->models.num_dice;
                info.expression = to_string(p->models);
                return;
            }
            if (std::holds_alternative<RecordDetonate>(e.steps.at(res.step))) {  // M168b (D-175)
                info.dice = 1;
                info.expression = "D6";
                return;
            }
            if (const auto* rd = std::get_if<RecordRedeploy>(&e.steps.at(res.step)); rd != nullptr && rd->up_to_dice) {
                info.dice = rd->up_to_dice->num_dice;  // M174 (D-187, CN3)
                info.expression = to_string(*rd->up_to_dice);
                return;
            }
            if (const auto* a = std::get_if<RecordAddModels>(&e.steps.at(res.step))) {  // M168b (D-175)
                info.dice = 1;
                info.expression = "D6";
                info.need = a->on;
                return;
            }
            if (const auto* deny = std::get_if<RecordDenyArrival>(&e.steps.at(res.step))) {  // M168b (D-175)
                info.dice = 1;
                info.expression = "D6";
                info.need = deny->on;
                return;
            }
            if (std::holds_alternative<RecordPsychicRoll>(e.steps.at(res.step))) {  // M174 (D-187): on a 1, battle-shocked
                info.dice = 1;
                info.expression = "D6";
                info.need = 2;
                return;
            }
            if (const auto* d = std::get_if<RecordDestroyModel>(&e.steps.at(res.step))) {  // M168 (D-174)
                info.dice = d->counted ? res.rule.count : static_cast<int>(res.doomed.size());  // D-240: counted
                info.expression = std::to_string(info.dice) + "D6";
                info.need = d->on;
                return;
            }
            if (const int n = std::get<RecordRollStep>(e.steps.at(res.step)).option_dice; n != 0) {
                // M168 (D-174): a roll of options' dice, or those re-rolled.
                info.dice = n;
                if (!res.faces.empty()) {
                    info.dice = 0;
                    for (std::size_t k = 0; k < res.faces.size(); ++k) {
                        if ((res.reroll.value_or(0) & (1u << k)) != 0) ++info.dice;
                    }
                }
                info.expression = std::to_string(info.dice) + "D6";
                return;
            }
            info.dice = 1;
            info.expression = "D6";
            if (std::get<RecordRollStep>(e.steps.at(res.step)).table.empty()) {
                info.need = std::get<RecordRollStep>(e.steps.at(res.step)).on;
            }
            return;
        default:
            return;
    }
}

bool rule_casualties_pending(const GameState& state) {
    return state.flow.rule_running && state.flow.rule_running->wounded && state.flow.rule_running->mortal_rolled;
}

namespace {
// M161 (D-167, G6): the mortal wounds the running rule inflicts on its wounded unit, with the riders' "add 1" ("if it
// suffers one or more mortal wounds as a result of that Dark Pact, add 1 to the number of mortal wounds it suffers").
int mortal_wounds_with_riders(const GameState& state, const RuleResolution& res) {
    if (res.mortal_wounds <= 0 || !res.wounded || !records_in_play(state)) return res.mortal_wounds;
    const Unit* u = state.find_unit(*res.wounded);
    if (u == nullptr) return res.mortal_wounds;
    int n = res.mortal_wounds;
    for (const RecordRider& x : record_riders(state, *u, res.rule.record)) n += x.mortal_wounds_add;
    return n;
}
}  // namespace

int rule_mortal_wounds_owed(const GameState& state) {
    return rule_casualties_pending(state) ? mortal_wounds_with_riders(state, *state.flow.rule_running) : 0;
}

void resolve_rule_casualties(GameState& state, const std::vector<ModelId>& priority, Events& events) {
    RuleResolution& res = running(state);
    const RecordEffect& e = effect_of(state, res.rule);
    const bool psychic = current_psychic(e, res);  // M159 (D-165): a pool's too
    const UnitId id = res.wounded.value();
    // M168 (D-174): mortal wounds on the rule's own model alone (its first: "that PSYKER model").
    std::optional<ModelId> only;
    if (!std::holds_alternative<RecordPool>(e.steps.at(res.step)) &&
        !std::holds_alternative<RecordDestroyModel>(e.steps.at(res.step)) && current_mortal_wounds(e, res).model) {
        const Unit* u = find_any_unit(state, id);
        const std::vector<ModelId> own = u != nullptr ? rule_source_models(state, res, *u) : std::vector<ModelId>{};
        if (!own.empty()) only = own.front();
    }
    const int count = mortal_wounds_with_riders(state, res);  // M161 (D-167, G6)
    // M188 (D-214, HL1): a later heal of "that many" reads them (kept only by an effect with such a heal).
    const bool heals_inflicted = std::any_of(e.steps.begin(), e.steps.end(), [](const RecordStep& s) {
        const auto* h = std::get_if<RecordHeal>(&s);
        return h != nullptr && h->from_mortal_wounds;
    });
    if (heals_inflicted) res.inflicted += count;
    res.wounded.reset();
    res.mortal_wounds = 0;
    res.mortal_rolled = false;
    // 06.02 (D-013's casualty order); 22.03: a psychic ability's are psychic attacks.
    inflict_mortal_wounds_by_priority(state, *find_any_unit(state, id), count, priority, events, psychic, only);
}

namespace {

// M168 (D-174): whether the attack being allocated is a Psychic Attack (22.03), for an attack_allocated "if".
bool allocated_attack_psychic(const GameState& state) {
    if (!state.flow.attack || !state.flow.attack->current) return false;
    const AttackFlow& f = *state.flow.attack;
    const BatchInProgress& b = *f.current;
    return attack_wound_origin(f.batches[b.batch].profile, b.mortal).psychic_attack;
}

// The rules a model's player can use as an attack is allocated to it (Resilient Organism's D 0; M168, D-174: Null
// Nodules' grant, only for a Psychic Attack), in the window's order.
std::vector<TriggeredRule> allocation_rules(const GameState& state, const Unit& target, ModelId model) {
    std::vector<TriggeredRule> out;
    if (!records_in_play(state)) return out;
    Trigger t;
    t.kind = RecordTrigger::AttackAllocated;
    t.unit = target.id;
    t.model = model;
    for (const TriggeredRule& r : triggered_rules(state, t)) {
        const RecordEffect& e = effect_of(state, r);
        if (r.side != target.side || (!e.zero_damage && !e.allocated_grant)) continue;
        if (e.trigger->psychic_attack && !allocated_attack_psychic(state)) continue;
        out.push_back(r);
    }
    return out;
}

}  // namespace

std::optional<TriggeredRule> allocation_rule(const GameState& state, const Unit& target, ModelId model) {
    std::vector<TriggeredRule> rules = allocation_rules(state, target, model);
    if (rules.empty()) return std::nullopt;
    return rules.front();
}

bool allocation_rule_possible(const GameState& state, const Unit& target) {
    if (!records_in_play(state)) return false;
    return std::any_of(target.models.begin(), target.models.end(),
                       [&](const Model& m) { return allocation_rule(state, target, m.id).has_value(); });
}

void open_allocation_window(GameState& state, UnitId target, ModelId model, std::size_t step) {
    const Unit& u = *state.find_unit(target);
    std::vector<TriggeredRule> rules = allocation_rules(state, u, model);
    if (rules.empty()) {
        state.flow.attack.value().current.value().allocations_answered = step + 1;
        return;
    }
    // Resilient Organism's "when an attack is allocated to this model": the target's player's window (05.04 Select
    // Model; own decision: only for an attack that inflicts damage, the only one the D of which matters).
    StratagemWindow w{WindowTiming::AttackAllocated, std::nullopt, target, step, {}, {}, {}};
    w.sides = {u.side};
    w.triggered = std::move(rules);
    state.flow.window = std::move(w);
}

// ---- ChooseRuleOption and SelectRuleTargets (D-147 section 4) ----

std::vector<GameAction> legal_for(const GameState& state, const decision::ChooseRuleOption& d) {
    std::vector<GameAction> out;
    if (const int up_to = running_choose_up_to(state); up_to > 0 && d.options < 31) {
        // M181b (D-199, F5): "select up to two": each set of one to N options (the larger first, own decision, as
        // SelectRuleTargets' up to N), in option order.
        for (int size = up_to; size >= 1; --size) {
            for (std::uint32_t bits = 1; bits < (1u << d.options); ++bits) {
                if (std::popcount(bits) == size) out.push_back(action::ChooseRuleOption{kOptionSet | bits});
            }
        }
        return out;
    }
    const std::optional<std::uint32_t> excluded = running_excluded_option(state);  // M151 (D-153)
    for (std::uint32_t o = 0; o < d.options; ++o) {
        if (o != excluded && !running_option_spent(state, o)) out.push_back(action::ChooseRuleOption{o});
    }
    return out;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::SelectRuleTargets& d) {
    std::vector<GameAction> out;
    const auto n = static_cast<std::size_t>(d.count);
    if (d.up_to && d.or_none) {
        // M202 (D-232, OR3): "up to N" that may be none: the sets of one to N first, none last.
        decision::SelectRuleTargets some = d;
        some.or_none = false;
        out = legal_for(state, some);
        out.push_back(action::SelectRuleTargets{});
        return out;
    }
    if (d.up_to) {
        // M163 (D-169): one to n of them (the larger first, own decision), each set in candidate order.
        for (std::size_t size = n; size >= 1; --size) {
            if (d.candidates.size() <= 10) {
                for (std::vector<UnitId>& s : nonempty_subsets(d.candidates)) {
                    if (s.size() == size) out.push_back(action::SelectRuleTargets{std::move(s)});
                }
            } else {
                out.push_back(action::SelectRuleTargets{
                    std::vector<UnitId>(d.candidates.begin(), d.candidates.begin() + static_cast<std::ptrdiff_t>(size))});
            }
        }
        return out;
    }
    if (n == 1) {
        for (const UnitId u : d.candidates) out.push_back(action::SelectRuleTargets{{u}});
        return out;
    }
    if (d.candidates.size() <= 10) {
        for (std::vector<UnitId>& s : nonempty_subsets(d.candidates)) {
            if (s.size() == n) out.push_back(action::SelectRuleTargets{std::move(s)});
        }
        return out;
    }
    out.push_back(action::SelectRuleTargets{std::vector<UnitId>(d.candidates.begin(), d.candidates.begin() +
                                                                                          static_cast<std::ptrdiff_t>(n))});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::ChooseRuleOption& a) {
    const auto& d = std::get<decision::ChooseRuleOption>(state.pending->kind);
    if (const int up_to = running_choose_up_to(state); up_to > 0) {
        // M181b (D-199, F5): a set of one to N of its options.
        const std::uint32_t bits = a.option & ~kOptionSet;
        const int n = std::popcount(bits);
        if ((a.option & kOptionSet) == 0 || a.option == kEveryOption || d.options >= 31 || bits >= (1u << d.options) ||
            n < 1 || n > up_to) {
            return ValidationResult::failure("D-199: " + record_name(state, d.record) + " selects one to " +
                                             std::to_string(up_to) + " of its " + std::to_string(d.options) +
                                             " options (a set of them)");
        }
        return ValidationResult::success();
    }
    if (a.option >= d.options) {
        return ValidationResult::failure("D-150: " + record_name(state, d.record) + " has " + std::to_string(d.options) +
                                         " options (0-" + std::to_string(d.options - 1) + "), not " +
                                         std::to_string(a.option));
    }
    if (running_excluded_option(state) == a.option) {
        return ValidationResult::failure("D-153: " + record_name(state, d.record) + " can't select " +
                                         rule_option_label(state, d.record, d.effect, a.option) +
                                         ": its restriction excludes the one already selected");
    }
    if (running_doctrine_step(state) != nullptr && running_option_spent(state, a.option)) {
        return ValidationResult::failure("D-180: " + record_name(state, d.record) + " can't select " +
                                         rule_option_label(state, d.record, d.effect, a.option) +
                                         ": each combat doctrine can be selected once per battle (and once more for "
                                         "each extra selection)");
    }
    if (running_option_spent(state, a.option)) {
        return ValidationResult::failure("D-164: " + record_name(state, d.record) + " has already selected " +
                                         rule_option_label(state, d.record, d.effect, a.option) +
                                         " this battle (each option once)");
    }
    return ValidationResult::success();
}

ValidationResult validate_details(const GameState& state, Side, const action::SelectRuleTargets& a) {
    const auto& d = std::get<decision::SelectRuleTargets>(state.pending->kind);
    const std::string name = record_name(state, d.record);
    if (d.up_to && ((a.units.empty() && !d.or_none) || a.units.size() > static_cast<std::size_t>(d.count))) {
        return ValidationResult::failure("D-169: " + name + " selects up to " + std::to_string(d.count) + " units, not " +
                                         std::to_string(a.units.size()));
    }
    if (!d.up_to && a.units.size() != static_cast<std::size_t>(d.count)) {
        return ValidationResult::failure("D-150: " + name + " selects " + std::to_string(d.count) + " unit(s), not " +
                                         std::to_string(a.units.size()));
    }
    std::vector<UnitId> seen;
    for (const UnitId u : a.units) {
        if (!contains(d.candidates, u)) {
            return ValidationResult::failure("D-150: " + unit_label(u) + " can't be selected by " + name);
        }
        if (contains(seen, u)) return ValidationResult::failure("D-150: " + unit_label(u) + " is listed twice");
        seen.push_back(u);
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side side, const action::ChooseRuleOption& a, DiceSource&, Events& events) {
    RuleResolution& res = running(state);
    if (const auto* sm = std::get_if<RecordSelectModel>(&effect_of(state, res.rule).steps.at(res.step))) {
        // M188 (D-214, SM1): the model selected.
        select_rule_model(state, side, select_model_candidates(state, res.rule, *sm).at(a.option), a.option, events);
        return;
    }
    if (std::holds_alternative<RecordHeal>(effect_of(state, res.rule).steps.at(res.step))) {
        choose_heal_option(state, a.option, events);  // M188 (D-214, RP2): a change's use, or the re-roll
        return;
    }
    if (const auto* io = std::get_if<RecordIssueOrder>(&effect_of(state, res.rule).steps.at(res.step))) {
        issue_order_chosen(state, side, res, *io, a.option, events);  // M202 (D-232)
        return;
    }
    if (const auto* sf = std::get_if<RecordSelectFeature>(&effect_of(state, res.rule).steps.at(res.step))) {
        // M174 (D-187, TR3): the terrain feature selected: the effect's entry holds for the units within it.
        const auto c = feature_candidates(state, res.rule.unit, *sf).at(a.option);
        const TerrainFeature& f = state.terrain.at(c.first).features.at(c.second);
        events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, a.option,
                                                 state.terrain[c.first].name + ": " + f.name});
        if (ActiveRuleEffect* x = entry_of(state, res.rule)) x->feature = c;
        next_step(res);
        return;
    }
    if (const auto* sec = std::get_if<RecordSecure>(&effect_of(state, res.rule).steps.at(res.step))) {
        // M174 (D-187, OB1): the objective selected is secured (14.03).
        const std::uint32_t i = secure_candidates(state, res.rule.side, res.rule.unit, *sec).at(a.option);
        events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, a.option,
                                                 state.mission->objectives.at(i).name});
        secure_objective(state, res, i, events);
        next_step(res);
        return;
    }
    if (const auto* ds = std::get_if<RecordDoctrineStep>(&effect_of(state, res.rule).steps.at(res.step))) {
        // M173 (D-180): the doctrine selected; progress makes it active.
        events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, a.option,
                                                 rule_option_label(state, res.rule.record, res.rule.effect, a.option)});
        res.doctrines = {doctrine_options(state, res.rule, *ds).at(a.option)};
        res.started = true;
        return;
    }
    if (const auto* d = std::get_if<RecordDestroyModel>(&effect_of(state, res.rule).steps.at(res.step))) {
        // M168 (D-174): the models picked: that one, or the first N (of one filter: alike).
        events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, a.option,
                                                 rule_option_label(state, res.rule.record, res.rule.effect, a.option)});
        const Unit* u = destroy_subject(state, res, *d);
        const std::vector<ModelId> c = u != nullptr ? destroy_candidates(*d, *u) : std::vector<ModelId>{};
        if (d->up_to == 1) {
            if (a.option < c.size()) res.doomed = {c[a.option]};
        } else {
            res.doomed.assign(c.begin(), c.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(c.size(), a.option + 1)));
        }
        res.started = true;
        return;
    }
    if (const auto* roll = std::get_if<RecordRollStep>(&effect_of(state, res.rule).steps.at(res.step));
        roll != nullptr && roll->option_dice != 0) {
        // M168 (D-174): the Warlord's re-roll of a roll of options: the dice to re-roll (none: keep them).
        events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, a.option,
                                                 rule_option_label(state, res.rule.record, res.rule.effect, a.option)});
        res.reroll = a.option;
        return;
    }
    if (ActiveRuleEffect* x = entry_of(state, res.rule)) {
        x->option = a.option;  // its blocks hold from now
        write_core_grants(state, res.rule, effect_of(state, res.rule), x->selected, a.option);  // M158 (D-164)
        share_once(state, res.rule, *x);  // M203 (D-233, ST3)
    }
    if (const auto* c = std::get_if<RecordChoose>(&effect_of(state, res.rule).steps.at(res.step)); c != nullptr && !c->as.empty()) {
        renew_next_orders(state, res.rule, c->as);  // M207 (D-237): "The next Order", of this choice
    }
    if (const auto* c = std::get_if<RecordChoose>(&effect_of(state, res.rule).steps.at(res.step)); c != nullptr && c->once_each) {
        // M158 (D-164, F2): each option once per battle.
        RuleUse use{res.rule.record, res.rule.effect, res.rule.side, std::nullopt, RuleLimit::OncePerBattle};
        use.option = a.option;
        state.rule_uses.push_back(use);
    }
    events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, a.option,
                                             rule_option_label(state, res.rule.record, res.rule.effect, a.option)});
    const std::vector<std::uint32_t>& gated = effect_of(state, res.rule).step_option;
    if (std::any_of(gated.begin(), gated.end(), [](std::uint32_t o) { return o != 0; })) {
        res.chosen = a.option;  // M164 (D-170): its "if_option" steps
    }
    next_step(res);
}

void apply_details(GameState& state, Side side, const action::SelectRuleTargets& a, DiceSource&, Events& events) {
    if (detonate_running(state)) {  // M168b (D-175): the enemy unit a model detonates at (Floating Death)
        if (!a.units.empty()) detonate_selected(state, a.units.front());
        return;
    }
    if (RuleResolution& res = running(state);
        std::holds_alternative<RecordIssueOrder>(effect_of(state, res.rule).steps.at(res.step))) {
        issue_order_also(state, side, res, a.units, events);  // M202 (D-232, OR3): the Order's other units
        return;
    }
    select_rule_units(state, side, a.units, events);
}

namespace {

// M206 (D-236): the models a select_model step selected under the name a select step's filter reads ("selected": N; with
// "own", the rule's own unit's selection), in the units it selects: none unless every such entry selected a model.
std::vector<ModelId> named_selection_models(const GameState& state, const TriggeredRule& rule, const RecordSelect& sel,
                                            const std::vector<UnitId>& units) {
    std::vector<ModelId> out;
    if (sel.units.selected.empty()) return out;
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (x.side != rule.side || x.name != sel.units.selected) continue;
        if (sel.units.own && x.unit != rule.unit) continue;
        if (std::none_of(units.begin(), units.end(), [&](UnitId u) { return contains(x.selected, u); })) continue;
        if (x.selected_models.empty()) return {};  // a selection of units: each unit whole
        out.insert(out.end(), x.selected_models.begin(), x.selected_models.end());
    }
    return out;
}

}  // namespace

void select_rule_units(GameState& state, Side side, const std::vector<UnitId>& units, Events& events) {
    RuleResolution& res = running(state);
    const RecordSelect& sel = std::get<RecordSelect>(effect_of(state, res.rule).steps.at(res.step));
    res.selected = units;
    const RecordEffect& e = effect_of(state, res.rule);
    // M158 (D-164, W1): a "selected" effect's blocks hold for the units selected (its entry keeps them, named or not),
    // and the core abilities it grants are written into their models.
    const bool for_selected = e.who == RecordWho::Selected;
    std::optional<std::uint32_t> chosen;
    // M206 (D-236): the units of another rule's named selection of a model ("the selected VEHICLE model"): that model.
    res.selected_models = named_selection_models(state, res.rule, sel, units);
    if (ActiveRuleEffect* x = entry_of(state, res.rule); x != nullptr && (!sel.as.empty() || for_selected)) {
        x->selected = units;
        x->selected_models = res.selected_models;
        chosen = x->option;
        share_once(state, res.rule, *x);  // M203 (D-233, ST3)
    }
    if (for_selected) {
        write_core_grants(state, res.rule, e, units, std::nullopt);
        if (chosen) write_core_grants(state, res.rule, e, units, chosen);  // a choice made before the selection
    }
    // M176 (D-192, F5): "count": "all" with no unit of the filter selects none, without an event (as a count of none).
    if (!sel.all || !units.empty()) {
        events.push_back(event::RuleUnitsSelected{record_name(state, res.rule.record), side, sel.as, units});
    }
    if (sel.becomes != RecordBecomes::Nothing && !units.empty()) {
        // M207 (D-237): the later steps' trigger's unit, or the unit they are of.
        if (sel.becomes == RecordBecomes::Trigger) {
            res.rule.about = units.front();
        } else {
            if (!res.user) res.user = res.rule.unit;
            res.rule.unit = units.front();
            res.rule.models.clear();
        }
    }
    next_step(res);
}

void select_rule_model(GameState& state, Side side, std::pair<UnitId, ModelId> pick, std::uint32_t option,
                       Events& events) {
    RuleResolution& res = running(state);
    const RecordEffect& e = effect_of(state, res.rule);
    // Worded before the entry keeps the model (a model selected once each is no candidate after).
    const std::string label = rule_option_label(state, res.rule.record, res.rule.effect, option);
    // The model's unit is the effect's selection (a later step's "selected"), the model its own (its entry keeps it).
    res.selected = {pick.first};
    res.selected_models = {pick.second};
    if (ActiveRuleEffect* x = entry_of(state, res.rule)) {
        x->selected = {pick.first};
        x->selected_models = {pick.second};
    }
    if (e.who == RecordWho::Selected) write_core_grants(state, res.rule, e, {pick.first}, std::nullopt);
    events.push_back(event::RuleOptionChosen{record_name(state, res.rule.record), side, res.rule.unit, option, label});
    next_step(res);
}

void activate_progress(GameState& state, const RuleResolution& res, const RecordActivate& act) {
    // M188 (D-214, RP1): each unit activates its own definition of the activation (a unit without one doesn't: own
    // decision), queued first in unit order, so each resolves before what waited for this rule (its window).
    std::vector<UnitId> units;
    if (act.units == RecordUnits::Selected) {
        units = res.selected;
    } else if (res.rule.unit) {
        units = {*res.rule.unit};
    }
    std::vector<QueuedRule> q;
    for (const UnitId id : units) {
        const Unit* u = state.find_unit(id);
        if (u == nullptr) u = find_in_reserves_or_aboard(state, id);  // RP3: a unit in Strategic Reserves too
        if (u == nullptr || is_destroyed(*u)) continue;
        const std::optional<ActivationRef> def = unit_activation(state, *u, act.name);
        if (!def) continue;
        TriggeredRule r{def->record, def->effect, u->side, u->id, {}, {}};
        // "If it is a Cryptek unit, it reanimates an additional 1 wound."
        if (act.add != 0 && (!act.add_if || record_unit_matches(state, *act.add_if, u->side, *u))) r.activation_add = act.add;
        q.push_back(QueuedRule{std::nullopt, std::move(r)});
    }
    state.flow.rule_queue.insert(state.flow.rule_queue.begin(), q.begin(), q.end());
}

bool stratagem_reads_wounded(const GameState& state) {
    return records_in_play(state) && stratagem_reads(state, [](const RecordStratagem& s) { return s.target.wounded; });
}

}  // namespace wh40k::core::detail
