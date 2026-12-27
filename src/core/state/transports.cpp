#include "core/state/transports.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

#include "core/geometry/distance.hpp"
#include "core/geometry/oval.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"

namespace wh40k::core {

namespace {

std::string unit_text(UnitId id) { return "unit " + std::to_string(id.v); }
std::string model_text(ModelId id) { return "model " + std::to_string(id.v); }

Side turn_side_of(const GameState& state) {
    return state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);
}

// "TRANSPORT" (02.05: case-insensitive, as has_keyword).
bool is_transport(const Unit& u) { return has_keyword(u, "Transport"); }

// 24.26 [ONE SHOT]: a weapon with a [ONE SHOT] profile (24.14 step 2 excludes it).
bool is_one_shot(const Weapon& w) {
    return std::any_of(w.profiles.begin(), w.profiles.end(),
                       [](const WeaponProfile& p) { return p.has<ability::OneShot>(); });
}

}  // namespace

const EmbarkedUnit* find_embarked(const GameState& state, UnitId id) {
    for (const EmbarkedUnit& e : state.embarked) {
        if (e.unit.id == id) return &e;
    }
    return nullptr;
}

std::vector<const Unit*> embarked_units(const GameState& state, UnitId transport) {
    std::vector<const Unit*> out;
    for (const EmbarkedUnit& e : state.embarked) {
        if (e.transport == transport) out.push_back(&e.unit);
    }
    return out;
}

const Unit* find_unit_anywhere(const GameState& state, UnitId id) {
    if (const Unit* u = state.find_unit(id)) return u;
    for (const std::vector<Unit>* list : {&state.undeployed, &state.reserves}) {
        for (const Unit& u : *list) {
            if (u.id == id) return &u;
        }
    }
    if (const EmbarkedUnit* e = find_embarked(state, id)) return &e->unit;
    return nullptr;
}

// ---- 18.01 ----

int model_spaces(const TransportCapacity& capacity, const Unit& unit, const Model& model, const GameState* state,
                 const Unit* transport) {
    // M174b (D-189, TP2): "takes up 0 transport capacity", "takes up the space of 2 models" (a record's, own decision:
    // instead of the TRANSPORT's own count). M204 (D-234, FD1): within a TRANSPORT of its filter only.
    if (state != nullptr && records_in_play(*state)) {
        if (const std::optional<int> s = record_transport_spaces(*state, unit, model, transport)) return *s;
    }
    int spaces = 1;
    for (const TransportCost& c : capacity.costs) {
        if (model_has_keyword(unit, model, c.keyword)) spaces = std::max(spaces, c.models);
    }
    return spaces;
}

namespace {

// A capacity's keyword on `model`: its keywords (model_has_keyword, D-109), or (M185, D-211; app 02.01.01: "each
// datasheet name acts as an additional keyword for that unit") its datasheet's name: "10 NECRON WARRIOR models".
bool capacity_keyword(const Unit& unit, const Model& model, std::string_view k) {
    if (model_has_keyword(unit, model, k)) return true;
    const AttachedUnit* part = attached_part_of(unit, model.id);
    const std::string_view name = part != nullptr ? part->name : unit.name;
    return std::equal(name.begin(), name.end(), k.begin(), k.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

// Whether `model` has every keyword of the capacity and none of its exclusions.
bool in_main_pool(const TransportCapacity& cap, const Unit& unit, const Model& model) {
    return std::all_of(cap.keywords.begin(), cap.keywords.end(),
                       [&](const std::string& k) { return capacity_keyword(unit, model, k); }) &&
           std::none_of(cap.excluded_keywords.begin(), cap.excluded_keywords.end(),
                        [&](const std::string& k) { return capacity_keyword(unit, model, k); });
}

// M185 (D-211): whether `model`, not eligible for the capacity, is eligible for its second pool.
bool in_also_pool(const TransportCapacity& cap, const Unit& unit, const Model& model) {
    return cap.also && !in_main_pool(cap, unit, model) &&
           std::all_of(cap.also->keywords.begin(), cap.also->keywords.end(),
                       [&](const std::string& k) { return capacity_keyword(unit, model, k); });
}

}  // namespace

TransportLoad unit_load(const TransportCapacity& capacity, const Unit& unit, const GameState* state,
                        const Unit* transport) {
    TransportLoad load;
    if (capacity.units) {  // M185 (D-211): "1 NECRONS INFANTRY unit"
        load.main = 1;
        return load;
    }
    for (const Model& m : unit.models) {
        if (in_also_pool(capacity, unit, m)) {
            ++load.also;
        } else {
            load.main += model_spaces(capacity, unit, m, state, transport);
        }
    }
    return load;
}

int unit_spaces(const TransportCapacity& capacity, const Unit& unit, const GameState* state, const Unit* transport) {
    return unit_load(capacity, unit, state, transport).main;
}

int spaces_used(const GameState& state, UnitId transport) { return load_used(state, transport).main; }

TransportLoad load_used(const GameState& state, UnitId transport) {
    const Unit* t = find_unit_anywhere(state, transport);
    if (t == nullptr || !t->transport) return {};
    TransportLoad used;
    for (const Unit* u : embarked_units(state, transport)) used += unit_load(*t->transport, *u, &state, t);
    return used;
}

std::optional<std::string> capacity_problem(const Unit& transport, const Unit& unit, TransportLoad used,
                                            const GameState* state) {
    const std::string who = unit_text(unit.id);
    const std::string where = unit_text(transport.id);
    if (transport.side != unit.side) return "18.01: " + where + " is not a friendly TRANSPORT of " + who;
    if (!is_transport(transport)) return "18.01: " + where + " is not a TRANSPORT";
    if (!transport.transport) {
        return "18.01 (D-113): " + where + "'s transport capacity is not in its datasheet, so no unit can embark "
               "within it";
    }
    if (unit.id == transport.id || unit.transport || is_transport(unit)) {
        return "18.01 (D-113): " + who + " is a TRANSPORT and can't embark within another";
    }
    const TransportCapacity& cap = *transport.transport;
    const bool records = state != nullptr && records_in_play(*state);
    // M174b (D-189, TP2): "While this model is leading a unit, it can embark within any TRANSPORT that its Bodyguard unit
    // can embark within" (Authority of the Inquisition): checked once the bodyguard part's models are.
    bool bodyguard_eligible = true;
    if (records && is_attached(unit)) {
        for (const Model& m : unit.models) {
            if (!is_bodyguard_model(unit, m.id)) continue;
            for (const std::string& k : cap.keywords) {
                bodyguard_eligible = bodyguard_eligible && capacity_keyword(unit, m, k);
            }
            for (const std::string& k : cap.excluded_keywords) {
                bodyguard_eligible = bodyguard_eligible && !capacity_keyword(unit, m, k);
            }
        }
    }
    for (const Model& m : unit.models) {
        if (records && is_attached(unit) && bodyguard_eligible && !is_bodyguard_model(unit, m.id) &&
            record_embarks_as_bodyguard(*state, unit, m)) {
            continue;
        }
        if (in_also_pool(cap, unit, m)) continue;  // M185 (D-211): the second pool's model
        // M204 (D-234, FD1): "as if it were an INFANTRY model" (Compact), within a TRANSPORT of its filter.
        std::vector<std::string> as;
        if (records) {
            if (const auto x = record_transport_space(*state, unit, m, &transport)) as = x->as_keywords;
        }
        for (const std::string& k : cap.keywords) {
            const auto same = [&k](const std::string& a) {
                return a.size() == k.size() && std::equal(a.begin(), a.end(), k.begin(), [](char x, char y) {
                           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
                       });
            };
            if (std::any_of(as.begin(), as.end(), same)) continue;
            if (!capacity_keyword(unit, m, k)) {
                return "18.01: " + model_text(m.id) + " of " + who + " is not eligible to embark within " + where +
                       " (it is not " + k + ")";
            }
        }
        for (const std::string& k : cap.excluded_keywords) {
            if (capacity_keyword(unit, m, k)) {
                return "18.01: " + model_text(m.id) + " of " + who + " is not eligible to embark within " + where +
                       " (it can't transport " + k + " models)";
            }
        }
    }
    const TransportLoad need = unit_load(cap, unit, state, &transport);
    const int left = std::max(0, cap.capacity - used.main);
    if (need.main > left) {
        if (cap.units) {  // M185 (D-211)
            return "18.01: " + where + " has a transport capacity of " + std::to_string(cap.capacity) + " unit" +
                   (cap.capacity == 1 ? "" : "s") + ", and " + std::to_string(used.main) + " already embarked";
        }
        return "18.01: " + who + " takes up the space of " + std::to_string(need.main) + " models, and " + where +
               " has " + std::to_string(left) + " left of its transport capacity of " + std::to_string(cap.capacity);
    }
    if (cap.also && need.also > std::max(0, cap.also->capacity - used.also)) {  // M185 (D-211)
        return "18.01: " + who + " has " + std::to_string(need.also) + " model(s) for " + where + "'s capacity of " +
               std::to_string(cap.also->capacity) + " " + cap.also->keywords.front() + "... model(s), with " +
               std::to_string(std::max(0, cap.also->capacity - used.also)) + " left";
    }
    return std::nullopt;
}

const Unit* find_in_reserves_or_aboard(const GameState& state, UnitId id) {
    if (const Unit* u = find_in_reserves(state, id)) return u;
    const EmbarkedUnit* e = find_embarked(state, id);
    return e != nullptr && find_in_reserves(state, e->transport) != nullptr ? &e->unit : nullptr;
}

bool revived_model_fits(const GameState& state, const Unit& unit, const Model& model) {
    const EmbarkedUnit* e = find_embarked(state, unit.id);
    const Unit* t = e != nullptr ? find_unit_anywhere(state, e->transport) : nullptr;
    if (t == nullptr || !t->transport) return true;
    TransportLoad used;
    for (const Unit* u : embarked_units(state, t->id)) {
        if (u->id != unit.id) used += unit_load(*t->transport, *u, &state, t);
    }
    Unit with = unit;
    with.models.push_back(model);
    return !capacity_problem(*t, with, used, &state);
}

// ---- 18.02 ----

std::optional<std::string> embark_problem(const GameState& state, UnitId unit, UnitId transport) {
    // M174b (D-189, TP1): a rule's embark step: wholly within its range instead of within 3".
    const int rule_in = state.flow.embark == std::optional<UnitId>(unit) ? state.flow.embark_rule_in : 0;
    // M204 (D-234, EM1): a rule's embark of 18.02's form: within its distance, within a TRANSPORT of its filter.
    if (state.flow.embark == std::optional<UnitId>(unit) && state.flow.embark_rule && state.army_rules) {
        const RuleBlockRef& ref = *state.flow.embark_rule;
        const auto& recs = state.army_rules->records;
        if (ref.record < recs.size() && ref.effect < recs[ref.record].effects.size() &&
            ref.block < recs[ref.record].effects[ref.effect].steps.size()) {
            if (const auto* st = std::get_if<RecordEmbarkStep>(&recs[ref.record].effects[ref.effect].steps[ref.block])) {
                const Unit* t = state.find_unit(transport);
                const Unit* u = state.find_unit(unit);
                if (st->transports && t != nullptr && u != nullptr && !record_unit_matches(state, *st->transports, u->side, *t)) {
                    return "D-234: " + unit_text(transport) + " is not a TRANSPORT " + recs[ref.record].key.name +
                           " lets " + unit_text(unit) + " embark within";
                }
                return rule_embark_problem(state, unit, transport, 0, st->within_in);
            }
        }
    }
    return rule_embark_problem(state, unit, transport, rule_in);
}

std::optional<std::string> rule_embark_problem(const GameState& state, UnitId unit, UnitId transport, int rule_in,
                                               int within_in) {
    if (is_before_battle(state.flow.stage) || state.flow.battle_round < 1) {
        return "18.02: a unit embarks only once the first battle round has started";
    }
    const Unit* u = state.find_unit(unit);
    if (u == nullptr || is_destroyed(*u)) return "18.02: " + unit_text(unit) + " is not on the battlefield";
    const Unit* t = state.find_unit(transport);
    if (t == nullptr || is_destroyed(*t)) return "18.02: " + unit_text(transport) + " is not on the battlefield";
    if (t->side != u->side) return "18.02: " + unit_text(transport) + " is not a friendly TRANSPORT";
    if (records_in_play(state)) {  // M168b (D-175): "no units can embark within it" (Aerial Seeding)
        if (const auto ad = record_arrival_disembark(state, *t); ad && ad->no_embark) {
            return "D-175: no unit can embark within " + unit_text(transport) + " (a rule)";
        }
        // M174b (D-189, TP2): "units cannot embark within this TRANSPORT" (Deployment Complete).
        if (record_no_embark(state, *t)) return "D-189: no unit can embark within " + unit_text(transport) + " (a rule)";
        // M174b (D-189, MV2): "not eligible to ... embark within a TRANSPORT until the end of the turn" (Purgation Push).
        if (record_cannot_embark(state, *u)) {
            return "18.02 (D-189): " + unit_text(unit) + " is not eligible to embark within a TRANSPORT (a rule)";
        }
    }
    if (u->turn_flags.set_up_this_turn) {
        return "18.02: " + unit_text(unit) + " was set up on the battlefield this turn";
    }
    if (!is_transport(*t) || t->models.empty()) return "18.01: " + unit_text(transport) + " is not a TRANSPORT";
    const Model& tm = t->models.front();
    for (const Model& m : u->models) {
        if (rule_in > 0) {
            if (!wholly_within_of(pose_of(m), pose_of(tm), inches_to_mm(static_cast<float>(rule_in)))) {
                return "D-189: " + model_text(m.id) + " of " + unit_text(unit) + " is not wholly within " +
                       std::to_string(rule_in) + "\" of " + unit_text(transport);
            }
            continue;
        }
        const float range = within_in > 0 ? inches_to_mm(static_cast<float>(within_in)) : kEmbarkRangeMm;  // M204 (D-234)
        if (!within(base_distance(pose_of(m), pose_of(tm)), range)) {
            return "18.02: " + model_text(m.id) + " of " + unit_text(unit) + " is not within " +
                   std::to_string(within_in > 0 ? within_in : 3) + "\" of " + unit_text(transport);
        }
    }
    // M162 (D-168): the Marks of Chaos: "A unit can only embark within ... a TRANSPORT if both of those units share the
    // same keyword from the list above".
    if (const RecordMarks* marks = record_marks(state, u->side); marks != nullptr && marks->same_embarked) {
        const bool share = std::any_of(marks->keywords.begin(), marks->keywords.end(), [&](const std::string& k) {
            return has_keyword(*u, k) && has_keyword(*t, k);
        });
        if (!share) {
            return "18.02 (D-168): " + unit_text(unit) + " and " + unit_text(transport) +
                   " share no mark, so it can't embark within it (the Marks of Chaos)";
        }
    }
    return capacity_problem(*t, *u, load_used(state, transport), &state);
}

std::vector<UnitId> transports_to_embark(const GameState& state, UnitId unit) {
    std::vector<UnitId> out;
    const Unit* u = state.find_unit(unit);
    if (u == nullptr) return out;
    for (const Unit& t : state.units) {
        if (t.side != u->side || !t.transport || t.id == unit) continue;
        if (!embark_problem(state, unit, t.id)) out.push_back(t.id);
    }
    return out;
}

// ---- 18.04 / 18.05 ----

const DisembarkInProgress* current_disembark(const GameState& state) {
    if (state.flow.disembark) return &*state.flow.disembark;
    if (!state.flow.emergency_disembarks.empty() && !state.flow.attack) return &state.flow.emergency_disembarks.front();
    return nullptr;
}

bool made_ingress_move_this_phase(const GameState& state, const Unit& transport) {
    return transport.turn_flags.set_up_this_turn && phase_of(state.flow.stage) == Phase::Movement &&
           turn_side_of(state) == transport.side;
}

std::optional<std::string> disembark_problem(const GameState& state, UnitId unit) {
    const EmbarkedUnit* e = find_embarked(state, unit);
    if (e == nullptr) return "18.04: " + unit_text(unit) + " is not embarked within a TRANSPORT";
    if (state.flow.stage != Stage::MoveUnits || turn_side_of(state) != e->unit.side) {
        return "18.03: " + unit_text(unit) + " can disembark only in its player's Movement phase (the Move Units step)";
    }
    if (e->unit.phase_flags.selected_to_move) {
        return "09.02: " + unit_text(unit) + " has already been selected to move this phase";
    }
    const Unit* t = state.find_unit(e->transport);
    if (t == nullptr || is_destroyed(*t)) {
        return "18.04: " + unit_text(unit) + "'s TRANSPORT (" + unit_text(e->transport) + ") is not on the battlefield";
    }
    // M204 (D-234, EM1): "can disembark from a TRANSPORT after it has Advanced" (Vanguard Honours).
    if (t->turn_flags.advanced && !(records_in_play(state) && record_disembarks_after_advance(state, e->unit))) {
        return "18.04: " + unit_text(e->transport) + " has made an advance move this phase, so " + unit_text(unit) +
               " can't disembark from it";
    }
    if (t->turn_flags.fell_back) {
        return "18.04: " + unit_text(e->transport) + " has made a fall-back move this phase, so " + unit_text(unit) +
               " can't disembark from it";
    }
    return std::nullopt;
}

std::optional<DisembarkMode> required_disembark_mode(const GameState& state, UnitId unit) {
    const EmbarkedUnit* e = find_embarked(state, unit);
    if (e == nullptr) return std::nullopt;
    const Unit* t = state.find_unit(e->transport);
    if (t != nullptr && (t->phase_flags.made_normal_move || made_ingress_move_this_phase(state, *t))) {
        return DisembarkMode::Rapid;
    }
    // M204 (D-234, EM1): after its TRANSPORT Advanced (Vanguard Honours): as a Rapid disembark ("cannot declare a charge
    // that turn").
    if (t != nullptr && t->turn_flags.advanced) return DisembarkMode::Rapid;
    return DisembarkMode::Tactical;
}

std::vector<DisembarkMode> rule_disembark_modes(const GameState& state, UnitId unit) {
    std::vector<DisembarkMode> out;
    if (!records_in_play(state)) return out;
    const EmbarkedUnit* e = find_embarked(state, unit);
    if (e == nullptr) return out;
    const Unit* t = state.find_unit(e->transport);
    if (t == nullptr || is_destroyed(*t)) return out;
    // Drop Pod Assault: an assault disembark move as the TRANSPORT arrives ("When this unit is set up, all units embarked
    // within this unit must make a disembark/assault disembark move").
    if (const auto ad = record_arrival_disembark(state, *t); ad && ad->assault && made_ingress_move_this_phase(state, *t)) {
        out.push_back(DisembarkMode::Assault);
    }
    for (const RecordDisembark& d : record_disembark_modes(state, *t)) {
        // App 18.06: "That TRANSPORT has not made an advance/fall-back move this phase" (it ended a normal move); app
        // 18.07: none (it ended an advance move).
        const bool moved = d.after == MoveType::Normal
                               ? t->phase_flags.made_normal_move && !t->turn_flags.advanced && !t->turn_flags.fell_back
                               : t->turn_flags.advanced;
        if (moved && std::find(out.begin(), out.end(), *d.mode) == out.end()) out.push_back(*d.mode);
    }
    return out;
}

std::optional<std::string> disembark_mode_problem(const GameState& state, UnitId unit, DisembarkMode mode) {
    if (mode == DisembarkMode::Assault || mode == DisembarkMode::Shock) {
        // M174b (D-189, TP1): app 18.06 / 18.07, by the TRANSPORT's rule: embarked within it on the battlefield, not
        // embarked this phase (selected to move: it moved, then embarked), in its player's Move Units step.
        const EmbarkedUnit* e = find_embarked(state, unit);
        if (e == nullptr) return "18.04: " + unit_text(unit) + " is not embarked within a TRANSPORT";
        if (state.flow.stage != Stage::MoveUnits || turn_side_of(state) != e->unit.side) {
            return "18.03: " + unit_text(unit) + " can disembark only in its player's Movement phase (the Move Units step)";
        }
        if (e->unit.phase_flags.selected_to_move) {
            return "09.02: " + unit_text(unit) + " has already been selected to move this phase";
        }
        const std::vector<DisembarkMode> modes = rule_disembark_modes(state, unit);
        if (std::find(modes.begin(), modes.end(), mode) == modes.end()) {
            return std::string(mode == DisembarkMode::Assault ? "18.06" : "18.07") + " (D-189): " +
                   unit_text(e->transport) + " has no rule that lets " + unit_text(unit) + " make " +
                   (mode == DisembarkMode::Assault ? "an assault disembark move after its normal move this phase"
                                                   : "a shock disembark move after its advance move this phase");
        }
        return std::nullopt;
    }
    if (auto p = disembark_problem(state, unit)) return p;
    if (mode == DisembarkMode::Emergency) {
        return std::string("18.05: an emergency disembark move is made only when the TRANSPORT is destroyed");
    }
    const DisembarkMode required = required_disembark_mode(state, unit).value_or(DisembarkMode::Tactical);
    const UnitId transport = find_embarked(state, unit)->transport;
    if (required == DisembarkMode::Rapid) {
        if (mode != DisembarkMode::Rapid) {
            return "18.04: " + unit_text(transport) + " made a normal or ingress move this phase, so " + unit_text(unit) +
                   " must select the Rapid Disembark mode";
        }
        return std::nullopt;
    }
    if (mode == DisembarkMode::Rapid) {
        return "18.04: Rapid Disembark is for a TRANSPORT that made a normal or ingress move this phase; " +
               unit_text(transport) + " did not";
    }
    if (mode == DisembarkMode::Combat && propose_disembark(state, unit, DisembarkMode::Tactical)) {
        return "18.04: " + unit_text(unit) + " can be set up as the Tactical Disembark mode describes, so it must select "
               "that mode";
    }
    return std::nullopt;
}

std::optional<action::DeployUnit> propose_current_disembark(const GameState& state) {
    const DisembarkInProgress* d = current_disembark(state);
    if (d == nullptr) return std::nullopt;
    if (d->mode == DisembarkMode::Emergency) {
        std::optional<EmergencyPlan> plan = emergency_disembark_plan(state);
        if (!plan || plan->proposal.models.empty()) return std::nullopt;
        return std::move(plan->proposal);
    }
    return propose_disembark(state, d->unit, d->mode);
}

bool wholly_within_of(const BasePose& model, const BasePose& transport, float distance_mm) {
    const float r = model.base.shape == BaseShape::Round ? model.base.diameter_mm * 0.5f
                                                         : std::max(model.base.diameter_mm, model.base.length_mm) * 0.5f;
    const BasePose point{model.position, Base{BaseShape::Round, 0.0f, 0.0f}, 0.0f};
    return within(base_distance(point, transport) + r, distance_mm);
}

// ---- 24.31 ----

std::optional<float> dedicated_transport_scouts_mm(const GameState& state, const Unit& unit) {
    if (!has_keyword(unit, "Dedicated Transport")) return std::nullopt;
    const std::vector<const Unit*> aboard = embarked_units(state, unit.id);
    if (aboard.empty()) return std::nullopt;
    std::optional<float> lowest;
    for (const Unit* u : aboard) {
        const std::optional<float> x = scout_move_mm(*u);  // every model has Scouts (D-109's per-model rule)
        if (!x) return std::nullopt;
        lowest = lowest ? std::min(*lowest, *x) : *x;
    }
    return lowest;
}

std::optional<float> scout_move_distance_mm(const GameState& state, const Unit& unit) {
    const std::optional<float> own = scout_move_mm(unit);
    const std::optional<float> carried = dedicated_transport_scouts_mm(state, unit);
    if (own && carried) return std::max(*own, *carried);
    return own ? own : carried;
}

// ---- 24.14 ----

std::optional<int> firing_deck_x(const Unit& unit) { return firing_deck(unit.abilities); }

std::vector<FiringDeckWeapon> firing_deck_options(const GameState& state, UnitId transport) {
    std::vector<FiringDeckWeapon> out;
    const Unit* t = state.find_unit(transport);
    if (t == nullptr || !firing_deck_x(*t)) return out;
    for (const Unit* u : embarked_units(state, transport)) {
        if (u->phase_flags.selected_to_shoot) continue;  // 24.14 step 1
        for (const Model& m : u->models) {
            for (std::size_t w = 0; w < m.weapons.size(); ++w) {
                if (m.weapons[w].kind != WeaponKind::Ranged || is_one_shot(m.weapons[w])) continue;  // step 2
                out.push_back(FiringDeckWeapon{m.id, w});
            }
        }
    }
    return out;
}

int firing_deck_weight(const GameState& state, const Unit& transport, ModelId model) {
    if (!records_in_play(state)) return 1;
    for (const Unit* u : embarked_units(state, transport.id)) {
        if (const Model* m = find_model(*u, model)) {
            const auto x = record_transport_space(state, *u, *m, &transport);
            return x ? x->firing_deck : 1;
        }
    }
    return 1;
}

std::optional<std::string> firing_deck_problem(const GameState& state, const action::Shoot& a) {
    if (a.firing_deck.empty()) return std::nullopt;
    const std::string who = unit_text(a.unit);
    if (a.type == ShootingType::Snap || state.flow.stage != Stage::Shoot) {
        return std::string("24.14: Firing Deck is used in your Shooting phase when the TRANSPORT is selected to shoot, "
                           "not with snap shooting (15.09)");
    }
    const Unit* t = state.find_unit(a.unit);
    if (t == nullptr) return "24.14: " + who + " is not on the battlefield";
    const std::optional<int> x = firing_deck_x(*t);
    if (!x) return "24.14: " + who + " has no Firing Deck";
    // M204 (D-234, FD1): a model whose weapons count as N models' weapons counts N against X (Embarking).
    int counted = 0;
    for (const FiringDeckWeapon& f : a.firing_deck) counted += firing_deck_weight(state, *t, f.model);
    if (counted > *x) {
        return "24.14: " + who + "'s Firing Deck " + std::to_string(*x) + " selects up to " + std::to_string(*x) +
               " models embarked within it, not " + std::to_string(counted) +
               (counted != static_cast<int>(a.firing_deck.size()) ? " (D-234: as models' weapons counted)" : "");
    }
    const std::vector<FiringDeckWeapon> options = firing_deck_options(state, a.unit);
    for (std::size_t i = 0; i < a.firing_deck.size(); ++i) {
        const FiringDeckWeapon& f = a.firing_deck[i];
        for (std::size_t k = 0; k < i; ++k) {
            if (a.firing_deck[k].model == f.model) {
                return "24.14: " + model_text(f.model) + " is selected more than once (one ranged weapon per model)";
            }
        }
        if (std::find(options.begin(), options.end(), f) == options.end()) {
            return "24.14: " + model_text(f.model) + "'s weapon " + std::to_string(f.weapon_index) +
                   " can't be selected: the model must be embarked within " + who +
                   " (its unit not selected to shoot this phase), and the weapon one of its ranged weapons that isn't "
                   "[ONE SHOT]";
        }
    }
    return std::nullopt;
}

GameState with_firing_deck(const GameState& state, const action::Shoot& a) {
    GameState out = state;
    if (a.firing_deck.empty()) return out;
    Unit* t = out.find_unit(a.unit);
    Model& tm = t->models.front();
    for (const FiringDeckWeapon& f : a.firing_deck) {
        const Model* m = nullptr;
        for (const Unit* u : embarked_units(state, a.unit)) {
            if (m == nullptr) m = find_model(*u, f.model);
        }
        tm.weapons.push_back(m->weapons.at(f.weapon_index));
    }
    return out;
}

}  // namespace wh40k::core
