// M104 (D-106): the first unit core abilities applied: 24.12 Feel No Pain and 24.08 Deadly Demise.
//
// Feel No Pain X+ (24.12) is rolled by the model's controlling player, one D6 per wound it would lose:
// - for an attack (05.04) and a critical wound's mortal wounds (24.10) in the attack flow, one RollDice{FeelNoPain} per
//   attack once its model is selected and its damage known (attack_flow.cpp, as D-096's damage rolls);
// - for any other set of mortal wounds (06.02: a hazard roll's, a stratagem's, a deadly demise's), one RollDice for the
//   whole set once its casualty order is given, a D6 per mortal wound used in order (FlowState::feel_no_pain, here).
// Deadly Demise X (24.08): each model with it that is destroyed queues a FlowState::deadly_demises entry. Those of models
// destroyed by an attack wait until the attacking unit's attacks are resolved (app 05.04.04); the others are resolved as
// soon as the mortal wounds that destroyed the model are inflicted. Each entry: the D6 (its player's RollDice), on a 6
// the instance that applies (24.02, its player's choice when they differ), the units within 6" of the model, X per unit
// (rolled per unit when random), then each unit's 06.02 in unit order, with its player's casualty order. Once a side has
// no models on the battlefield nothing more of any deadly demise is resolved: the game ends (D-007, as D-071 and D-099;
// D-271: not in a mission-pack game, whose battle goes on, D-128).

#include <algorithm>
#include <stdexcept>
#include <string>

#include "core/engine/internal.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

namespace {

constexpr int kDeadlyDemiseSuccess = 6;      // 24.08: "on a 6, that model suffers a deadly demise"
constexpr float kDeadlyDemiseRangeIn = 6.0f;  // 24.08: "each unit within 6" of that model"

bool side_has_models_left(const GameState& state, Side side) {
    return std::any_of(state.units.begin(), state.units.end(),
                       [side](const Unit& u) { return u.side == side && !is_destroyed(u); });
}

// D-271: in a mission-pack game the battle doesn't end when a side has no models left (D-128), so a deadly demise is
// still resolved there: this is true unless a side's last model is gone in a game that ends on it (D-007).
bool both_sides_have_models(const GameState& state) {
    if (is_mission_pack(state)) return true;
    return side_has_models_left(state, Side::A) && side_has_models_left(state, Side::B);
}

const Unit& unit_of(const GameState& state, UnitId id) {
    const Unit* u = find_unit_anywhere(state, id);  // M111 (D-113): a disembarking unit's mortal wounds are embarked
    if (u == nullptr) throw std::logic_error("D-106: unknown " + unit_label(id));
    return *u;
}

// The text of the unit's unreadable instance of `ability` ("Deadly Demise", "Feel No Pain"), when it has no readable
// one: the engine reports it rather than ignoring it.
// D-109 (M107): every part's abilities (an attached unit's leader's too).
std::optional<std::string> unreadable_only(const Unit& unit, std::string_view ability, bool readable) {
    if (readable) return std::nullopt;
    for (const unit_ability::Unknown& u : unreadable_core_abilities(all_part_abilities(unit))) {
        if (u.ability == ability) return u.text;
    }
    return std::nullopt;
}

// The model's own part's unreadable instance of `ability` (D-109: 24.08 is per model).
std::optional<std::string> unreadable_model_only(const Unit& unit, const Model& model, std::string_view ability) {
    for (const unit_ability::Unknown& u : unreadable_core_abilities(model_abilities(unit, model))) {
        if (u.ability == ability) return u.text;
    }
    return std::nullopt;
}

// The distinct instances of Deadly Demise, in datasheet order (24.02: the player selects among different ones).
// D-109 (M107): 24.08 "Each time a model with this ability is destroyed": the model's own datasheet's (19.04).
std::vector<DiceExpr> distinct_instances(const Unit& unit, const Model& model) {
    std::vector<DiceExpr> out;
    for (const DiceExpr& x : deadly_demise(model_abilities(unit, model))) {
        if (std::find(out.begin(), out.end(), x) == out.end()) out.push_back(x);
    }
    return out;
}

// 24.08 / D-009: the units within 6" of the destroyed model, measured to where its base was (app 05.04.06), in unit
// order: friend and foe alike, its own unit too while it has models.
std::vector<UnitId> units_within_six(const GameState& state, const Model& model) {
    std::vector<UnitId> out;
    for (const Unit& u : state.units) {
        if (is_destroyed(u)) continue;
        const std::optional<float> d = model_distance_to_unit(pose_of(model), u);
        if (d && within(*d, inches_to_mm(kDeadlyDemiseRangeIn))) out.push_back(u.id);
    }
    return out;
}

void fill_fixed_mortal_wounds(DeadlyDemiseInProgress& e) {
    if (e.x && e.x->is_fixed()) e.mortal_wounds.assign(e.units.size(), e.x->fixed_value());
}

// The next unit of the entry to suffer mortal wounds: from `next`, one still on the battlefield with some owed.
std::optional<std::size_t> next_unit(const GameState& state, const DeadlyDemiseInProgress& e) {
    for (std::size_t i = e.next; i < e.units.size() && i < e.mortal_wounds.size(); ++i) {
        const Unit* u = state.find_unit(e.units[i]);
        if (u != nullptr && !is_destroyed(*u) && e.mortal_wounds[i] > 0) return i;
    }
    return std::nullopt;
}

DeadlyDemiseInProgress& front_of(GameState& state) {
    if (state.flow.deadly_demises.empty()) throw std::logic_error("D-106: no deadly demise is being resolved");
    return state.flow.deadly_demises.front();
}
const DeadlyDemiseInProgress& front_of(const GameState& state) {
    if (state.flow.deadly_demises.empty()) throw std::logic_error("D-106: no deadly demise is being resolved");
    return state.flow.deadly_demises.front();
}

ModelChooser priority_chooser(const std::vector<ModelId>& priority) {
    return [&priority](const Unit&, std::span<const ModelId> options) {
        for (const ModelId id : priority) {
            if (std::find(options.begin(), options.end(), id) != options.end()) return id;
        }
        throw std::logic_error("06.02: the casualty order has no legal model");
    };
}

// 06.02 for `count` mortal wounds with the casualty priority; `fnp_dice` are 24.12's D6s, one per mortal wound in order
// (empty without the ability).
void inflict_now(GameState& state, Unit& u, int count, const std::vector<ModelId>& priority,
                 const std::vector<int>& fnp_dice, Events& events, bool psychic = false,
                 std::optional<ModelId> only = {}) {
    const Unit before = u;
    std::size_t next = 0;
    const FeelNoPainRoller roller = [&fnp_dice, &next](const Unit&, ModelId, int wounds) {
        if (next + static_cast<std::size_t>(wounds) > fnp_dice.size()) {
            throw std::logic_error("24.12: a Feel No Pain roll is missing");
        }
        std::vector<int> out(fnp_dice.begin() + static_cast<std::ptrdiff_t>(next),
                             fnp_dice.begin() + static_cast<std::ptrdiff_t>(next + static_cast<std::size_t>(wounds)));
        next += static_cast<std::size_t>(wounds);
        return out;
    };
    MortalWoundsResult result;
    if (only && find_model(u, *only) != nullptr) {
        // M168 (D-174): on that model alone, as a unit of it (the excess lost once it is destroyed).
        Unit alone = u;
        std::erase_if(alone.models, [&only](const Model& m) { return m.id != *only; });
        result = inflict_mortal_wounds(alone, count, priority_chooser({*only}), false,
                                       fnp_dice.empty() ? FeelNoPainRoller{} : roller, psychic, feel_no_pain_of(state));
        const auto it = std::find_if(u.models.begin(), u.models.end(), [&only](const Model& m) { return m.id == *only; });
        if (alone.models.empty()) {
            u.models.erase(it);
        } else {
            *it = alone.models.front();
        }
    } else {
        result = inflict_mortal_wounds(u, count, priority_chooser(priority), false,
                                       fnp_dice.empty() ? FeelNoPainRoller{} : roller, psychic,
                                       feel_no_pain_of(state));  // M168 (D-174)
    }
    events.push_back(event::MortalWoundsInflicted{u.id, result});
    note_wounds_lost(state, before, result.steps);  // M210 (D-240)
    if (!result.steps.empty()) report_unreadable_feel_no_pain(u, events);
    for (const DamageResult& d : result.steps) {
        if (d.destroyed) model_destroyed(state, before, d.model, events);
    }
    // D-121: who inflicted them, read from the flow; an embarked unit (a disembark's hazards) is not on the battlefield.
    if (is_destroyed(u)) {
        const Model* last = nullptr;  // M159 (D-165): measured to its last model
        for (const DamageResult& d : result.steps) {
            if (d.destroyed) last = find_model(before, d.model);
        }
        unit_destroyed(state, u.id, mortal_wounds_cause(state, u.id), state.find_unit(u.id) != nullptr, events, last);
    }
}

}  // namespace

// ---- 24.12 Feel No Pain ----

FeelNoPainOf feel_no_pain_of(const GameState& state) {
    if (!records_in_play(state)) return {};
    return [&state](const Unit& unit, const Model& model, WoundOrigin origin) {
        return model_feel_no_pain(state, unit, model, origin);
    };
}

void report_unreadable_feel_no_pain(const Unit& unit, Events& events) {
    if (auto text = unreadable_only(unit, "Feel No Pain", has_feel_no_pain(unit))) {
        events.push_back(event::UnreadableAbility{unit.id, *text, "24.12"});
    }
}

// ---- M105 (D-107): 24.33 Stealth, 24.24 Lone Operative and 24.13 Fights First, unreadable ----

void report_unreadable_target_abilities(const GameState& state, const std::vector<WeaponSelection>& selections,
                                        Events& events) {
    std::vector<UnitId> seen;
    for (const WeaponSelection& sel : selections) {
        if (std::find(seen.begin(), seen.end(), sel.target) != seen.end()) continue;
        seen.push_back(sel.target);
        const Unit* t = state.find_unit(sel.target);
        if (t == nullptr) continue;
        if (auto text = unreadable_only(*t, "Stealth", has_stealth(*t))) {
            events.push_back(event::UnreadableAbility{t->id, *text, "24.33"});
        }
        if (auto text = unreadable_only(*t, "Lone Operative", lone_operative_mm(*t).has_value())) {
            events.push_back(event::UnreadableAbility{t->id, *text, "24.24"});
        }
    }
}

// ---- M117 (D-119): the app's 24.39 Damaged, unreadable ----

void report_unreadable_damaged(const Unit& unit, Events& events) {
    if (auto text = unreadable_only(unit, "Damaged", damaged(all_part_abilities(unit)).has_value())) {
        events.push_back(event::UnreadableAbility{unit.id, *text, "24.39"});
    }
}

// ---- M106 (D-108): 24.31 Scouts and 24.20 Infiltrators, unreadable ----

void report_unreadable_scouts(const GameState& state, Events& events) {
    for (const Unit& u : state.units) {
        if (is_destroyed(u)) continue;
        if (auto text = unreadable_only(u, "Scouts", scout_move_mm(u).has_value())) {
            events.push_back(event::UnreadableAbility{u.id, *text, "24.31"});
        }
    }
}

void report_unreadable_infiltrators(const Unit& unit, Events& events) {
    if (auto text = unreadable_only(unit, "Infiltrators", has_infiltrators(unit))) {
        events.push_back(event::UnreadableAbility{unit.id, *text, "24.20"});
    }
}

void report_unreadable_fights_first(const GameState& state, Events& events) {
    for (const Unit& u : state.units) {
        if (is_destroyed(u)) continue;
        if (auto text = unreadable_only(u, "Fights First", has_fights_first(u))) {
            events.push_back(event::UnreadableAbility{u.id, *text, "24.13"});
        }
    }
}

void inflict_mortal_wounds_by_priority(GameState& state, Unit& u, int count, const std::vector<ModelId>& priority,
                                       Events& events, bool psychic, std::optional<ModelId> only) {
    // M168b (D-175): or held for the moment "when ... suffers a mortal wound" (Catalytic Biofortification), with one in
    // play (mortal_wounds_moment).
    if (count > 0 && (unit_feel_no_pain(state, u, WoundOrigin{true, psychic}) ||
                      (records_in_play(state) && trigger_in_play(state, RecordTrigger::SuffersMortalWounds)))) {
        // 24.12 (D-106): the unit's player rolls a D6 per mortal wound first (feel_no_pain_decision). D-109 (M107): in
        // an attached unit each D6 is read against the X of the model that would lose that wound, and a model without
        // the ability uses none (resolve_damage). M148 (D-150): a psychic ability's are psychic attacks (22.03).
        state.flow.feel_no_pain = PendingFeelNoPain{u.id, count, priority, psychic, only};
        return;
    }
    inflict_now(state, u, count, priority, {}, events, psychic, only);
}

bool mortal_wounds_moment(GameState& state, Events& events) {
    PendingFeelNoPain& p = *state.flow.feel_no_pain;
    if (!p.offered && trigger_in_play(state, RecordTrigger::SuffersMortalWounds)) {
        p.offered = true;
        Trigger t;
        t.kind = RecordTrigger::SuffersMortalWounds;
        t.unit = p.unit;
        if (open_moment_window(state, t)) return true;
    }
    Unit* u = find_any_unit(state, p.unit);
    if (u != nullptr && !unit_feel_no_pain(state, *u, WoundOrigin{true, p.psychic})) {
        const PendingFeelNoPain q = p;  // held only for the moment's window: no Feel No Pain roll is made
        state.flow.feel_no_pain.reset();
        inflict_now(state, *u, q.mortal_wounds, q.priority, {}, events, q.psychic, q.only);
        return true;
    }
    return false;
}

std::optional<PendingDecision> feel_no_pain_decision(const GameState& state) {
    const PendingFeelNoPain& p = state.flow.feel_no_pain.value();
    return PendingDecision{unit_of(state, p.unit).side, decision::RollDice{RollKind::FeelNoPain, p.unit}};
}

void make_mortal_wounds_feel_no_pain_roll(GameState& state, DiceSource& dice, Events& events) {
    const PendingFeelNoPain p = state.flow.feel_no_pain.value();
    state.flow.feel_no_pain.reset();
    Unit* u = find_any_unit(state, p.unit);  // M111 (D-113): a disembarking unit's hazard casualties, embarked
    if (u == nullptr) throw std::logic_error("D-106: unknown " + unit_label(p.unit));
    const std::vector<int> faces = roll_d6s(dice, p.mortal_wounds);
    events.push_back(event::FeelNoPainRolled{p.unit, std::nullopt,
                                             unit_feel_no_pain(state, *u, WoundOrigin{true, p.psychic}).value(), faces});
    inflict_now(state, *u, p.mortal_wounds, p.priority, faces, events, p.psychic, p.only);  // 06.02, each its D6 in order
}

// ---- 24.08 Deadly Demise ----

// D-109 (M107): once, for the last model of an attached unit's part destroyed while the unit has models left: the last
// of the part's models in `before` (the unit before the step) when none of them is left now.
void report_part_destroyed(const GameState& state, const Unit& before, ModelId model, Events& events) {
    if (before.attached.empty()) return;
    const Unit* now = state.find_unit(before.id);
    if (now == nullptr || now->models.empty()) return;  // UnitDestroyed says so
    const AttachedUnit* part = attached_part_of(before, model);
    const auto same_part = [&before, part](ModelId id) { return attached_part_of(before, id) == part; };
    if (std::any_of(now->models.begin(), now->models.end(), [&](const Model& m) { return same_part(m.id); })) return;
    std::optional<ModelId> last;
    for (const Model& m : before.models) {
        if (same_part(m.id)) last = m.id;
    }
    if (last != model) return;
    events.push_back(event::AttachedPartDestroyed{before.id, part != nullptr ? part->name : before.name, part == nullptr});
}

void model_destroyed(GameState& state, const Unit& before, ModelId model, Events& events) {
    events.push_back(event::ModelDestroyed{before.id, model});
    record_model_destroyed(state, before, model);  // M119 (D-121)
    report_part_destroyed(state, before, model, events);
    const Model* m = find_model(before, model);
    if (m == nullptr) return;
    // M111 (D-113): a model destroyed while not on the battlefield (embarked: a disembark's hazard rolls, 18.04 / 18.05)
    // has no deadly demise: no distance can be measured from it (app 01.02.04).
    if (state.find_unit(before.id) == nullptr) return;
    if (records_in_play(state)) {
        model_destroyed_triggers(state, before, *m, events);  // M159 (D-165)
        queue_set_back_up(state, before, *m);                 // M168b (D-175): Chirurgeon, Delightful Agonies
        check_datasheet_switch(state, before.id, events);     // M168b (D-175): Horrors are Pink
    }
    // M151 (D-153): app 05.04.05: under a fight-on-death rule it is not removed from play yet (its D6 first).
    if (queue_fight_on_death(state, before, *m)) return;
    model_removed(state, before, *m, events);
}

// M204 (D-234, DD1): the success of `model`'s Deadly Demise D6 as it is destroyed now: its own rules, and those of the
// weapon whose attacks are being resolved.
int destroyed_demise_need(const GameState& state, const Unit& before, const Model& model) {
    if (!records_in_play(state)) return kDeadlyDemiseSuccess;
    std::optional<UnitId> attacker;
    std::string weapon;
    if (const std::optional<AttackFlow>& f = state.flow.attack) {
        attacker = f->attacker;
        if (f->current && f->current->batch < f->batches.size() && !f->batches[f->current->batch].selections.empty()) {
            weapon = selected_profile_name(state, f->attacker, f->selections[f->batches[f->current->batch].selections.front()]);
        }
    }
    return record_deadly_demise_need(state, before, model, attacker, weapon);
}

// The rules a destroyed model's removal from play resolves (18.03's emergency disembarks, then 24.08).
void model_removed(GameState& state, const Unit& before, const Model& model, Events& events, int need) {
    const Model* m = &model;
    // 18.03: a TRANSPORT model destroyed: each unit embarked within it owes an emergency disembark move (18.05), made
    // before this model's deadly demise (24.08: "after the units embarked within it ... have made their emergency
    // disembark moves"; queued first, so resolved first).
    queue_emergency_disembarks(state, before, *m, events);
    const std::vector<DiceExpr> instances = distinct_instances(before, *m);
    if (instances.empty()) {
        if (auto text = unreadable_model_only(before, *m, "Deadly Demise")) {
            events.push_back(event::UnreadableAbility{before.id, *text, "24.08"});
        }
        return;
    }
    DeadlyDemiseInProgress e{before.id, *m};
    if (instances.size() == 1) e.x = instances.front();  // otherwise selected on a 6 (24.02)
    // M204 (D-234, DD1): a rule's "on a N+ instead" (its own, or the destroying weapon's), or the success kept when the
    // model was destroyed (a model kept in play first).
    e.need = std::min(need, destroyed_demise_need(state, before, *m));
    state.flow.deadly_demises.push_back(std::move(e));
}

// ---- M151 (D-153): app 05.04.05 Fight On Death ----

bool queue_fight_on_death(GameState& state, const Unit& before, const Model& model) {
    if (!records_in_play(state)) return false;
    if (queue_shoot_on_death(state, before, model)) return true;  // M204 (D-234, SD1)
    if (state.flow.stage != Stage::Fight) return false;
    const Unit* u = state.find_unit(before.id);
    // "if that model has not fought this phase" (own decision: its unit has not been selected to fight this phase).
    if (u == nullptr || u->phase_flags.selected_to_fight) return false;
    // M159 (D-165, T13): a "melee" rule's model destroyed by a melee attack of the attacking unit.
    const bool by_melee = state.flow.attack && state.flow.attack->context.type == AttackType::Fighting &&
                          state.flow.attack->attacker != before.id;
    // M159 (D-165, own decision): read on the unit as it was before these casualties, so a passive rule whose models
    // the same attacks destroyed (a unit wiped out, a one-model unit) still holds for its own deaths; and for the dying
    // model, so a bearer's rule ("this_model") holds for its own death.
    const std::optional<RecordFightOnDeathInForce> rule = record_fight_on_death(state, before, by_melee, &model);
    if (!rule) return false;
    FightOnDeathEntry e{before.id, model, rule->on, std::nullopt, rule->with_unit};
    e.demise_need = destroyed_demise_need(state, before, model);  // M204 (D-234, DD1): the weapon is known only now
    state.flow.fights_on_death.push_back(std::move(e));
    return true;
}

// M204 (D-234, SD1): a shoot on death: a model destroyed by an enemy unit's attacks (in its opponent's Shooting phase
// only, where the rule says so), its rule in force: its D6 waits for the attacks to be resolved, as a fight on death's.
bool queue_shoot_on_death(GameState& state, const Unit& before, const Model& model) {
    const std::optional<AttackFlow>& f = state.flow.attack;
    if (!f || f->attacker == before.id) return false;
    const Unit* attacker = state.find_unit(f->attacker);
    if (attacker == nullptr || attacker->side == before.side) return false;
    const std::optional<RecordShootOnDeathInForce> rule = record_shoot_on_death(state, before, model);
    if (!rule) return false;
    // "In your opponent's Shooting phase": the turn's player is the destroyer's (10.02's Shoot step).
    const Side turn = state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);
    if (rule->shooting_phase && (state.flow.stage != Stage::Shoot || turn == before.side)) return false;
    FightOnDeathEntry e{before.id, model, rule->on, std::nullopt, false};
    e.shoot = true;
    e.record = rule->record;
    e.destroyer = f->attacker;
    e.at_destroyer = rule->at_destroyer;
    e.normal_only = rule->normal_only;
    e.demise_need = destroyed_demise_need(state, before, model);
    state.flow.fights_on_death.push_back(std::move(e));
    return true;
}

bool fight_on_death_in_progress(const GameState& state) {
    return !state.flow.fights_on_death.empty() && !state.flow.attack;  // after the attacks, as 24.08 (app 05.04.04)
}

std::optional<PendingDecision> fight_on_death_decision(const GameState& state) {
    const FightOnDeathEntry& e = state.flow.fights_on_death.front();
    if (e.on == 0) return std::nullopt;  // M159 (D-165, T13): no roll (progress: fight_on_death_without_roll)
    return PendingDecision{unit_of(state, e.unit).side, decision::RollDice{RollKind::FightOnDeath, e.unit}};
}

namespace {

std::string fight_on_death_rule(const GameState& state, UnitId unit, const Model& model) {
    const Unit* u = state.find_unit(unit);
    const std::optional<RecordFightOnDeathInForce> rule =
        u != nullptr ? record_fight_on_death(state, *u, true, &model) : std::nullopt;
    return rule ? record_name(state, rule->record) : std::string("Fight on death");
}

}  // namespace

void describe_fight_on_death_roll(const GameState& state, RollDiceInfo& info) {
    const FightOnDeathEntry& e = state.flow.fights_on_death.front();
    info.dice = 1;
    info.model = e.model.id;
    info.need = e.on;
    info.rule = e.shoot ? record_name(state, e.record) : fight_on_death_rule(state, e.unit, e.model);  // D-234
}

void make_fight_on_death_roll(GameState& state, DiceSource& dice, Events& events) {
    settle_fight_on_death(state, roll_d6s(dice, 1).front(), events);
}

void fight_on_death_without_roll(GameState& state, Events& events) { settle_fight_on_death(state, std::nullopt, events); }

void settle_fight_on_death(GameState& state, std::optional<int> rolled, Events& events) {
    const FightOnDeathEntry e = state.flow.fights_on_death.front();
    state.flow.fights_on_death.erase(state.flow.fights_on_death.begin());
    const int roll = rolled.value_or(0);
    const bool stays = !rolled || roll >= e.on;  // M159 (D-165, T13): with no roll it stays
    if (rolled) {
        const std::string rule = e.shoot ? record_name(state, e.record) : fight_on_death_rule(state, e.unit, e.model);
        events.push_back(event::FightOnDeathRolled{rule, e.unit, e.model.id, roll, e.on, stays, e.shoot});
    }
    Unit* u = state.find_unit(e.unit);
    if (u == nullptr) return;
    if (!stays) {
        model_removed(state, *u, e.model, events, e.demise_need);  // removed from play now
        return;
    }
    // "do not remove it from play": back in its unit, which fights after the attacking unit (app 05.04.05's "fight
    // immediately after the attacking unit": with every model of the unit, as a forced fight outside the alternation,
    // own decision), and then removed.
    const auto at = std::find_if(u->models.begin(), u->models.end(), [&e](const Model& x) { return x.id.v > e.model.id.v; });
    u->models.insert(at, e.model);
    FightOnDeathEntry staying = e;
    staying.roll = roll;
    state.flow.fighting_dead.push_back(std::move(staying));
    if (e.shoot) {
        // M204 (D-234, SD1): it shoots once the attacking unit's attacks are resolved (its unit's RuleShoot, those models
        // only; with several, one shooting together), then it is removed (remove_fighting_dead).
        // The model shoots, whether or not its unit has been selected to shoot this phase (in its own turn, or by an
        // earlier shoot on death): the unit's flag is put back once the model is removed.
        FightOnDeathEntry& kept = state.flow.fighting_dead.back();
        const auto earlier = std::find_if(state.flow.fighting_dead.begin(), state.flow.fighting_dead.end() - 1,
                                          [&e](const FightOnDeathEntry& x) { return x.shoot && x.unit == e.unit; });
        kept.had_shot = earlier != state.flow.fighting_dead.end() - 1 ? earlier->had_shot : u->phase_flags.selected_to_shoot;
        u->phase_flags.selected_to_shoot = false;
        const auto same = [&e](const RuleShooting& r) { return r.unit == e.unit && r.record == e.record && !r.models.empty(); };
        if (state.flow.rule_shooter && same(*state.flow.rule_shooter)) {
            state.flow.rule_shooter->models.push_back(e.model.id);
            return;
        }
        auto& next = state.flow.rule_shooters_next;
        if (const auto it = std::find_if(next.begin(), next.end(), same); it != next.end()) {
            it->models.push_back(e.model.id);
            return;
        }
        RuleShooting shoot;
        shoot.record = e.record;
        shoot.unit = e.unit;
        shoot.target = e.at_destroyer ? e.destroyer : e.unit;  // any target names its own unit (D-233, RecordShootAt::Any)
        shoot.normal_only = e.normal_only;
        shoot.models = {e.model.id};
        shoot.any_target = !e.at_destroyer;
        allow_rule_shooting(state, std::move(shoot));
        return;
    }
    // M175 (D-191, F2): "When your unit has fought, or at the end of the phase (whichever comes first), that model is
    // removed": it stays with its unit, which fights in its turn (12.04) if it is eligible, and is not made to fight next.
    if (e.with_unit) return;
    u->phase_flags.forced_to_fight = true;
    u->phase_flags.eligible_to_fight_this_phase = true;
    const bool can_fight = !fight_type_problem(state, *u, FightType::Normal) || !fight_type_problem(state, *u, FightType::Overrun);
    if (!can_fight) {
        remove_fighting_dead(state, u->id, events);  // it can't fight: removed now
        return;
    }
    auto& forced = state.flow.forced_fights;
    if (std::find(forced.begin(), forced.end(), u->id) == forced.end()) forced.push_back(u->id);
}

void remove_fighting_dead(GameState& state, UnitId unit, Events& events) {
    auto& dead = state.flow.fighting_dead;
    if (std::none_of(dead.begin(), dead.end(), [unit](const FightOnDeathEntry& x) { return x.unit == unit; })) return;
    // M204 (D-234, SD1): a model another rule of its unit still lets shoot (a unit under two such rules) stays until then.
    const auto still_to_shoot = [&state, unit](const FightOnDeathEntry& x) {
        const auto& next = state.flow.rule_shooters_next;
        return x.shoot && std::any_of(next.begin(), next.end(), [&](const RuleShooting& r) {
                   return r.unit == unit && r.record == x.record &&
                          std::find(r.models.begin(), r.models.end(), x.model.id) != r.models.end();
               });
    };
    std::vector<FightOnDeathEntry> removed;
    for (auto it = dead.begin(); it != dead.end();) {
        if (it->unit == unit && !still_to_shoot(*it)) {
            removed.push_back(*it);
            it = dead.erase(it);
        } else {
            ++it;
        }
    }
    std::erase(state.flow.forced_fights, unit);
    Unit* u = state.find_unit(unit);
    if (u == nullptr) return;
    for (const FightOnDeathEntry& x : removed) {
        if (x.shoot) u->phase_flags.selected_to_shoot = x.had_shot;  // M204 (D-234, SD1): only the model shot
        const Unit before = *u;
        const auto it = std::find_if(u->models.begin(), u->models.end(), [&x](const Model& m) { return m.id == x.model.id; });
        if (it == u->models.end()) continue;  // destroyed again meanwhile (removed then)
        const Model model = *it;
        u->models.erase(it);
        events.push_back(event::FightingDeadRemoved{unit, model.id, x.shoot});
        model_removed(state, before, model, events, x.demise_need);
    }
    // Only the models shoot: the next ones do too, although the unit was selected to shoot for these.
    if (std::any_of(dead.begin(), dead.end(), [unit](const FightOnDeathEntry& x) { return x.unit == unit && x.shoot; })) {
        u->phase_flags.selected_to_shoot = false;
    }
}

void remove_all_fighting_dead(GameState& state, Events& events) {
    state.flow.rule_shooters_next.clear();  // M204 (D-234): the phase is over (none is left waiting then)
    while (!state.flow.fighting_dead.empty()) remove_fighting_dead(state, state.flow.fighting_dead.front().unit, events);
}

bool deadly_demise_in_progress(const GameState& state) {
    if (state.flow.deadly_demises.empty() || state.flow.attack) return false;  // app 05.04.04: after the attacks
    // D-272: not while it waits for the rules its moment triggered (M168, D-174: they resolve first): a rule's own
    // decisions (its mortal wounds' casualty order) are then answered by the rule, not by the deadly demise.
    return !deadly_demise_waits_for_rules(state);
}

// M204 (D-234, DD1): the success of the front entry's D6 (24.08's 6, or a rule's).
int demise_need(const DeadlyDemiseInProgress& e) { return e.need; }

std::optional<PendingDecision> deadly_demise_decision(const GameState& state) {
    if (!both_sides_have_models(state)) return std::nullopt;  // the game ends (deadly_demise_progress)
    const DeadlyDemiseInProgress& e = front_of(state);
    const Side side = unit_of(state, e.unit).side;
    if (!e.roll && e.automatic) return std::nullopt;  // M168 (D-174): no D6 (deadly_demise_progress)
    if (!e.roll) return PendingDecision{side, decision::RollDice{RollKind::DeadlyDemise, e.unit}};
    if (*e.roll < demise_need(e) || e.units.empty()) return std::nullopt;
    if (!e.x) return PendingDecision{side, decision::SelectDeadlyDemise{e.unit}};  // 24.02
    if (e.mortal_wounds.empty()) return PendingDecision{side, decision::RollDice{RollKind::DeadlyDemiseWounds, e.unit}};
    if (const std::optional<std::size_t> i = next_unit(state, e)) {
        // 06.02: the unit's controlling player selects the models (D-013), always asked (D-051).
        const Unit& target = unit_of(state, e.units[*i]);
        return PendingDecision{target.side, decision::OrderCasualties{target.id}};
    }
    return std::nullopt;
}

bool offer_deadly_demise(GameState& state, Events& events) {
    if (!both_sides_have_models(state)) return false;
    // M204 (D-234, DD1): a destroyed moment's stratagem that changes its TARGETs' Deadly Demise is offered before the D6
    // too: the roll waits for the rules triggered before it (that moment's window among them).
    const bool moment = trigger_in_play(state, RecordTrigger::DeadlyDemise);
    if (!moment && !any_record(state, &RuleRecord::demise_on_destroyed)) return false;
    DeadlyDemiseInProgress& e = front_of(state);
    if (e.offered || e.roll) return false;
    e.offered = true;
    if (!moment) return true;
    Trigger t;
    t.kind = RecordTrigger::DeadlyDemise;
    t.unit = e.unit;
    t.victim = e.model;
    (void)fire_trigger(state, t, events);
    return true;
}

bool deadly_demise_waits_for_rules(const GameState& state) {
    const DeadlyDemiseInProgress& e = front_of(state);
    return e.offered && !e.roll && triggered_rules_pending(state);
}

void deadly_demise_progress(GameState& state, Events& events) {
    if (both_sides_have_models(state) && front_of(state).automatic && !front_of(state).roll) {
        // M168 (D-174): no D6 (Detonator, Corrosive Viscera): the mortal wounds are inflicted as on a 6, recorded as one.
        DeadlyDemiseInProgress& e = front_of(state);
        e.roll = kDeadlyDemiseSuccess;
        e.units = units_within_six(state, e.model);
        fill_fixed_mortal_wounds(e);
        events.push_back(event::DeadlyDemiseRolled{e.unit, e.model.id, *e.roll, e.units, demise_need(e)});
        return;
    }
    if (!both_sides_have_models(state)) {
        // D-106 (as D-071, D-099 section 6): a side has no models left, so the game ends (D-007); nothing more is resolved.
        for (const DeadlyDemiseInProgress& e : state.flow.deadly_demises) {
            std::vector<UnitId> lapsed;
            for (std::size_t i = e.next; i < e.units.size(); ++i) lapsed.push_back(e.units[i]);
            events.push_back(event::DeadlyDemiseNotResolved{e.unit, e.model.id, std::move(lapsed)});
        }
        state.flow.deadly_demises.clear();
        return;
    }
    // The front entry is done: no deadly demise, no unit within 6", or every unit has suffered its mortal wounds.
    state.flow.deadly_demises.erase(state.flow.deadly_demises.begin());
}

void make_deadly_demise_roll(GameState& state, RollKind roll, DiceSource& dice, Events& events) {
    DeadlyDemiseInProgress& e = front_of(state);
    if (roll == RollKind::DeadlyDemise) {
        e.roll = roll_d6s(dice, 1).front();
        if (*e.roll >= demise_need(e)) {
            e.units = units_within_six(state, e.model);
            fill_fixed_mortal_wounds(e);
        }
        events.push_back(event::DeadlyDemiseRolled{e.unit, e.model.id, *e.roll, e.units, demise_need(e)});
        return;
    }
    if (roll == RollKind::DeadlyDemiseWounds) {
        // 24.08: "if this is a random number, roll separately for each unit within 6"".
        std::vector<CharacteristicRoll> rolls;
        for (std::size_t i = 0; i < e.units.size(); ++i) rolls.push_back(roll_characteristic(dice, e.x.value()));
        e.mortal_wounds.clear();
        for (const CharacteristicRoll& r : rolls) e.mortal_wounds.push_back(r.value);
        events.push_back(event::DeadlyDemiseWoundsRolled{e.unit, e.model.id, *e.x, e.units, std::move(rolls)});
        return;
    }
    throw std::logic_error("D-106: a deadly demise makes no " + std::string(roll_kind_name(roll)) + " roll");
}

void describe_deadly_demise_roll(const GameState& state, RollKind roll, RollDiceInfo& info) {
    const DeadlyDemiseInProgress& e = front_of(state);
    info.model = e.model.id;
    if (roll == RollKind::DeadlyDemise) {
        info.dice = 1;
        info.need = demise_need(e);
        return;
    }
    info.dice = e.x.value().num_dice * static_cast<int>(e.units.size());
    info.expression = to_string(*e.x);
}

int deadly_demise_mortal_wounds_owed(const GameState& state, UnitId target) {
    if (!deadly_demise_in_progress(state)) return 0;
    const DeadlyDemiseInProgress& e = front_of(state);
    const std::optional<std::size_t> i = next_unit(state, e);
    return i && e.units[*i] == target ? e.mortal_wounds[*i] : 0;
}

void resolve_deadly_demise_casualties(GameState& state, UnitId target, const std::vector<ModelId>& priority,
                                      Events& events) {
    DeadlyDemiseInProgress& e = front_of(state);
    const std::optional<std::size_t> i = next_unit(state, e);
    if (!i || e.units[*i] != target) throw std::logic_error("D-106: no deadly demise mortal wounds are owed by " +
                                                            unit_label(target));
    const int count = e.mortal_wounds[*i];
    e.mortal_wounds[*i] = 0;
    e.next = *i + 1;
    // `e` is not used past here: the infliction may queue more deadly demises.
    inflict_mortal_wounds_by_priority(state, *state.find_unit(target), count, priority, events);  // 06.02
}

// ---- 24.02 SelectDeadlyDemise ----

std::vector<GameAction> legal_for(const GameState& state, const decision::SelectDeadlyDemise&) {
    std::vector<GameAction> out;
    const std::size_t n = distinct_instances(unit_of(state, front_of(state).unit), front_of(state).model).size();
    for (std::size_t i = 0; i < n; ++i) out.push_back(action::SelectDeadlyDemise{i});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::SelectDeadlyDemise& a) {
    const std::size_t n = distinct_instances(unit_of(state, front_of(state).unit), front_of(state).model).size();
    if (a.instance >= n) {
        return ValidationResult::failure("24.02: " + unit_label(front_of(state).unit) + " has " + std::to_string(n) +
                                         " Deadly Demise instances, not one numbered " + std::to_string(a.instance));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::SelectDeadlyDemise& a, DiceSource&, Events& events) {
    DeadlyDemiseInProgress& e = front_of(state);
    e.x = distinct_instances(unit_of(state, e.unit), e.model).at(a.instance);
    fill_fixed_mortal_wounds(e);
    events.push_back(event::DeadlyDemiseSelected{e.unit, e.model.id, *e.x});
}

}  // namespace wh40k::core::detail

namespace wh40k::core {

std::vector<DiceExpr> deadly_demise_choices(const GameState& state) {
    if (!detail::deadly_demise_in_progress(state)) return {};
    return detail::distinct_instances(detail::unit_of(state, detail::front_of(state).unit), detail::front_of(state).model);
}

}  // namespace wh40k::core
