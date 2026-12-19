// M149 (D-151): a record's "heal" step: app 02.02.04 Healing or Regaining Lost Wounds (each wound to a model that has
// lost wounds, its player's pick when there are several; else a destroyed model, not a CHARACTER, revived with one
// wound) and app 01.02.03 Revived and Adding Models to a Unit ("return_models": up to the amount, with full wounds).
// A revived or returned model is set up by its player (decision::ReturnModel): wholly on the battlefield, in coherency
// with the models that started the phase there, engaged only with enemy units already engaged with the unit
// (returned_model_problem). The destroyed models are kept (Unit::destroyed_models) only while a side has such a record,
// so every other state is as before.

#include <algorithm>
#include <string>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/deployment.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core::detail {

namespace {

constexpr std::size_t kReturnPositions = 24;  // own decision (D-151): the answers listed per decision

const RecordHeal* running_heal(const GameState& state) {
    if (!state.flow.rule_running || !state.army_rules) return nullptr;
    const RuleResolution& res = *state.flow.rule_running;
    const RecordEffect& e = state.army_rules->records.at(res.rule.record).effects.at(res.rule.effect);
    if (res.step >= e.steps.size()) return nullptr;
    return std::get_if<RecordHeal>(&e.steps[res.step]);
}

bool has_heal_step(const RuleRecord& r) {
    return std::any_of(r.effects.begin(), r.effects.end(), [](const RecordEffect& e) {
        return std::any_of(e.steps.begin(), e.steps.end(),
                           [](const RecordStep& s) { return std::holds_alternative<RecordHeal>(s); });
    });
}

const RecordEffect& running_effect(const GameState& state) {
    const RuleResolution& res = *state.flow.rule_running;
    return state.army_rules->records.at(res.rule.record).effects.at(res.rule.effect);
}

// The unit healed, on the battlefield: the subject, or (M159, D-165, K3) the effect's one selected unit.
const Unit* subject_of(const GameState& state) {
    const RuleResolution& res = *state.flow.rule_running;
    const RecordHeal* h = running_heal(state);
    std::optional<UnitId> id = res.rule.unit;
    if (h != nullptr && h->units == RecordUnits::Selected) {
        id.reset();
        if (!res.selected.empty()) id = res.selected.front();
    }
    if (!id) return nullptr;
    const Unit* u = state.find_unit(*id);
    return u != nullptr && !is_destroyed(*u) ? u : nullptr;
}

// M159 (D-165, K3): the models the heal is for: of its "models" filter; the rule's own models where the effect is the
// bearer's ("this model regains"); once one model has regained a wound under "one_model", that model.
bool heals_model(const GameState& state, const RecordHeal* h, const Unit& u, const Model& m) {
    if (h == nullptr) return true;
    const RuleResolution& res = *state.flow.rule_running;
    if (h->models && !record_model_matches(*h->models, u, m)) return false;
    if (h->units == RecordUnits::Subject && running_effect(state).who == RecordWho::Models && !res.rule.models.empty() &&
        std::find(res.rule.models.begin(), res.rule.models.end(), m.id) == res.rule.models.end()) {
        return false;
    }
    return !(h->one_model && res.healed_model && *res.healed_model != m.id);
}

std::vector<ModelId> wounded_models(const GameState& state, const Unit& u) {
    const RecordHeal* h = running_heal(state);
    std::vector<ModelId> out;
    for (const Model& m : u.models) {
        if (is_wounded(u, m) && heals_model(state, h, u, m)) out.push_back(m.id);
    }
    return out;
}

// M159 (D-165, own decisions): a heal of one model, of all lost wounds, or of the bearer's own models revives none.
bool revives(const GameState& state, const RecordHeal& h) {
    if (h.return_models) return true;
    return !h.one_model && !h.all && running_effect(state).who != RecordWho::Models;
}

// The destroyed models that can be revived or returned: not CHARACTER models (app 02.02.04; own decision for a return,
// D-151), and none beyond the unit's starting strength (app 01.02.03), in the order destroyed. M159 (D-165): of the
// heal's "models" filter (returning models by keyword, or the Bodyguard models).
std::vector<ModelId> returnable(const GameState& state, const Unit& u) {
    const RecordHeal* h = running_heal(state);
    std::vector<ModelId> out;
    if (static_cast<int>(u.models.size()) >= u.starting_strength) return out;
    for (const Model& m : u.destroyed_models) {
        if (!is_character(u, m) && (h == nullptr || !h->models || record_model_matches(*h->models, u, m)) &&
            (h == nullptr || h->w_at_most == 0 || m.characteristics.wounds <= h->w_at_most)) {  // M168b (D-175)
            out.push_back(m.id);
        }
    }
    return out;
}

// "Models in that unit that started that phase on the battlefield": the unit's models but those this resolution
// returned.
std::vector<ModelId> partners_of(const GameState& state, const Unit& u) {
    const std::vector<ModelId>& returned = state.flow.rule_running->returned;
    std::vector<ModelId> out;
    for (const Model& m : u.models) {
        if (std::find(returned.begin(), returned.end(), m.id) == returned.end()) out.push_back(m.id);
    }
    return out;
}

const Model* destroyed_model(const Unit& u, ModelId id) {
    const auto it = std::find_if(u.destroyed_models.begin(), u.destroyed_models.end(),
                                 [id](const Model& m) { return m.id == id; });
    return it != u.destroyed_models.end() ? &*it : nullptr;
}

// The models of `ids` that can be set up somewhere (a position the scan finds).
std::vector<ModelId> placeable(const GameState& state, const Unit& u, const std::vector<ModelId>& ids) {
    std::vector<ModelId> out;
    const std::vector<ModelId> partners = partners_of(state, u);
    for (const ModelId id : ids) {
        if (!returned_model_positions(state, u.id, *destroyed_model(u, id), partners, 1).empty()) out.push_back(id);
    }
    return out;
}

}  // namespace

bool keeps_destroyed_models(const GameState& state, Side side) {
    if (!records_in_play(state)) return false;
    const ArmyRulesState& ar = *state.army_rules;
    return std::any_of(ar.attachments.begin(), ar.attachments.end(), [&](const RecordAttachment& a) {
        return a.side == side && has_heal_step(ar.records[a.record]);
    });
}

void keep_destroyed_model(GameState& state, const Unit& before, ModelId model) {
    if (!keeps_destroyed_models(state, before.side)) return;
    const Model* m = find_model(before, model);
    Unit* u = find_any_unit(state, before.id);
    if (m == nullptr || u == nullptr) return;
    u->destroyed_models.push_back(*m);
}

std::optional<PendingDecision> heal_decision(const GameState& state) {
    const RecordHeal* h = running_heal(state);
    const Unit* u = subject_of(state);
    if (h == nullptr || u == nullptr) return std::nullopt;
    const RuleResolution& res = *state.flow.rule_running;
    if (!res.started) {
        // progress sets the amount (M159: or heals them all); M168 (D-174): a retaliation's counted dice are rolled
        if (h->all || (h->amount.is_fixed() && h->counted_on == 0)) return std::nullopt;
        return PendingDecision{res.rule.side, decision::RollDice{RollKind::RuleRoll, u->id}};  // its player's (D-095)
    }
    if (res.heal_left <= 0) return std::nullopt;
    if (!h->return_models) {
        const std::vector<ModelId> wounded = wounded_models(state, *u);
        if (wounded.size() > 1) return PendingDecision{res.rule.side, decision::HealWound{u->id, wounded}};
        if (wounded.size() == 1) return std::nullopt;  // progress heals it
    }
    if (!revives(state, *h)) return std::nullopt;  // M159 (D-165): progress ends the step
    std::vector<ModelId> models = placeable(state, *u, returnable(state, *u));
    if (models.empty()) return std::nullopt;
    return PendingDecision{res.rule.side, decision::ReturnModel{u->id, std::move(models), h->return_models,
                                                                !h->return_models}};
}

bool heal_progress(GameState& state, Events& events) {
    const RecordHeal* h = running_heal(state);
    if (h == nullptr) return false;
    RuleResolution& res = *state.flow.rule_running;
    const Unit* subject = subject_of(state);
    if (!res.started && subject != nullptr && h->all) {
        // M159 (D-165, K3): "regains all of its lost wounds": each model the heal is for, to its full W.
        Unit& u = *state.find_unit(subject->id);
        for (const ModelId id : wounded_models(state, u)) {
            Model& m = *find_model(u, id);
            m.wounds_remaining = wounds_characteristic(u, m);
            events.push_back(event::ModelHealed{record_name(state, res.rule.record), u.id, m.id, m.wounds_remaining});
        }
        res.started = true;
        res.heal_left = 0;
        return true;
    }
    if (!res.started && subject != nullptr) {
        res.heal_left = h->amount.fixed_value();
        res.started = true;
        return true;
    }
    if (subject != nullptr && res.heal_left > 0 && !h->return_models) {
        const std::vector<ModelId> wounded = wounded_models(state, *subject);
        if (wounded.size() == 1) {
            Unit& u = *state.find_unit(subject->id);
            Model& m = *find_model(u, wounded.front());
            m.wounds_remaining += 1;  // app 02.02.04: one lost wound
            res.heal_left -= 1;
            if (h->one_model) res.healed_model = m.id;  // M159 (D-165): the rest to that model
            events.push_back(event::ModelHealed{record_name(state, res.rule.record), u.id, m.id, m.wounds_remaining});
            return true;
        }
    }
    // Nothing left to heal or return (the excess is lost, app 02.02.04), or the subject left the battlefield.
    res.heal_left = 0;
    res.healed_model.reset();
    res.step += 1;
    res.started = false;
    res.owed.clear();
    return true;
}

void roll_heal_amount(GameState& state, DiceSource& dice, Events& events) {
    const RecordHeal& h = *running_heal(state);
    RuleResolution& res = *state.flow.rule_running;
    CharacteristicRoll r = roll_characteristic(dice, h.amount);
    if (h.counted_on != 0) {
        // M168 (D-174): a retaliation's dice: a wound for each success, at most "max".
        r.dice.clear();
        r.value = 0;
        for (int k = 0; k < res.rule.count; ++k) {
            r.dice.push_back(dice.roll_d6());
            if (r.dice.back() >= h.counted_on) ++r.value;
        }
        if (h.max > 0) r.value = std::min(r.value, h.max);
    }
    res.heal_left = r.value;
    res.started = true;
    event::RuleDiceRolled rolled{record_name(state, res.rule.record), res.rule.side, res.rule.unit, r.dice, 0, 0, false};
    rolled.heal = r.value;
    rolled.return_models = h.return_models;
    events.push_back(std::move(rolled));
}

void describe_heal_roll(const GameState& state, RollDiceInfo& info) {
    const RecordHeal* h = running_heal(state);
    if (h == nullptr) return;
    info.dice = h->amount.num_dice;
    info.expression = to_string(h->amount);
    if (h->counted_on != 0) {  // M168 (D-174)
        info.dice = state.flow.rule_running->rule.count;
        info.expression = std::to_string(info.dice) + "D6";
        info.need = h->counted_on;
    }
}

bool heal_roll_running(const GameState& state) { return running_heal(state) != nullptr; }

std::vector<GameAction> legal_for(const GameState&, const decision::HealWound& d) {
    std::vector<GameAction> out;
    for (const ModelId m : d.models) out.push_back(action::HealWound{m});
    return out;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::ReturnModel& d) {
    std::vector<GameAction> out;
    if (d.optional) out.push_back(action::StopReturningModels{});  // "up to": none more (listed first, D-136)
    const Unit* u = state.find_unit(d.unit);
    if (u == nullptr || d.models.empty()) return out;
    // Own decision (D-151): the first model's positions the scan finds; any legal position validates.
    const Model& m = *destroyed_model(*u, d.models.front());
    for (const Position& p : returned_model_positions(state, u->id, m, partners_of(state, *u), kReturnPositions)) {
        out.push_back(action::ReturnModel{m.id, p, 0.0f});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::HealWound& a) {
    const auto& d = std::get<decision::HealWound>(state.pending->kind);
    if (std::find(d.models.begin(), d.models.end(), a.model) == d.models.end()) {
        return ValidationResult::failure("02.02.04: model " + std::to_string(a.model.v) + " of unit " +
                                         std::to_string(d.unit.v) + " has not lost a wound");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::HealWound& a, DiceSource&, Events& events) {
    RuleResolution& res = *state.flow.rule_running;
    Unit& u = *state.find_unit(subject_of(state)->id);  // the decision's unit: the heal's (the pending is answered)
    Model& m = *find_model(u, a.model);
    m.wounds_remaining += 1;  // app 02.02.04
    res.heal_left -= 1;
    if (running_heal(state)->one_model) res.healed_model = m.id;  // M159 (D-165)
    events.push_back(event::ModelHealed{record_name(state, res.rule.record), u.id, m.id, m.wounds_remaining});
}

ValidationResult validate_details(const GameState& state, Side, const action::ReturnModel& a) {
    const auto& d = std::get<decision::ReturnModel>(state.pending->kind);
    if (std::find(d.models.begin(), d.models.end(), a.model) == d.models.end()) {
        return ValidationResult::failure("01.02.03: model " + std::to_string(a.model.v) + " is not a destroyed model " +
                                         "that can return to unit " + std::to_string(d.unit.v) +
                                         (d.revive ? " (02.02.04: not a CHARACTER model)" : ""));
    }
    const Unit& u = *state.find_unit(d.unit);
    Model m = *destroyed_model(u, a.model);
    m.position = a.position;
    m.facing_deg = a.facing_deg;
    if (auto p = returned_model_problem(state, u.id, m, partners_of(state, u))) {
        return ValidationResult::failure(std::move(*p));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::ReturnModel& a, DiceSource&, Events& events) {
    const bool revive = !running_heal(state)->return_models;  // the decision's (the pending is answered)
    RuleResolution& res = *state.flow.rule_running;
    Unit& u = *state.find_unit(subject_of(state)->id);  // M159 (D-165): the heal's unit
    const auto it = std::find_if(u.destroyed_models.begin(), u.destroyed_models.end(),
                                 [&a](const Model& m) { return m.id == a.model; });
    Model m = std::move(*it);
    u.destroyed_models.erase(it);
    m.position = a.position;
    m.facing_deg = a.facing_deg;
    // App 01.02.03: with its full W (a return); app 02.02.04: with one wound remaining (a revive).
    m.wounds_remaining = revive ? 1 : wounds_characteristic(u, m);
    // Among the bodyguard models (the returned models are never CHARACTER models), in model order.
    std::size_t at = 0;
    while (at < u.models.size() && attached_part_of(u, u.models[at].id) == nullptr && u.models[at].id.v < m.id.v) ++at;
    events.push_back(event::ModelReturned{record_name(state, res.rule.record), u.id, m.id, m.position, m.facing_deg,
                                          m.wounds_remaining, revive});
    res.returned.push_back(m.id);
    res.heal_left -= 1;
    u.models.insert(u.models.begin() + static_cast<std::ptrdiff_t>(at), std::move(m));
}

ValidationResult validate_details(const GameState&, Side, const action::StopReturningModels&) {
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::StopReturningModels&, DiceSource&, Events&) {
    state.flow.rule_running->heal_left = 0;  // "up to": no more
}

}  // namespace wh40k::core::detail
