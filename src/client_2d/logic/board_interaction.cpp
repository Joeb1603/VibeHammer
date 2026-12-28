#include "board_interaction.hpp"

#include "army_rules_view.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <type_traits>
#include <variant>

#include "action_text.hpp"
#include "casualty_plan.hpp"
#include "core/engine/movement.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/queries.hpp"
#include "unit_style.hpp"
#include "warhead_view.hpp"

namespace wh40k::client {

namespace {

namespace a = core::action;

// The targets of an action that picks enemy units (charge, pile-in, consolidation), if it has any.
const std::vector<core::UnitId>* targets_of(const core::GameAction& action) {
    if (const auto* x = std::get_if<a::StartChargeMove>(&action)) return &x->targets;
    if (const auto* x = std::get_if<a::StartPileIn>(&action)) return &x->targets;
    if (const auto* x = std::get_if<a::StartConsolidation>(&action)) return &x->targets;
    return nullptr;
}

// The unit's models, in unit order.
std::vector<core::ModelId> unit_models(const core::GameState& state, core::UnitId unit) {
    std::vector<core::ModelId> out;
    if (const core::Unit* u = state.find_unit(unit)) {
        for (const core::Model& m : u->models) out.push_back(m.id);
    }
    return out;
}

const core::WeaponProfile* profile_at(const core::GameState& state, core::ModelId model, std::size_t weapon,
                                      std::size_t profile) {
    const core::Model* m = core::find_model(state, model);
    if (m == nullptr || weapon >= m->weapons.size() || profile >= m->weapons[weapon].profiles.size()) return nullptr;
    return &m->weapons[weapon].profiles[profile];
}

void add_help(const core::WeaponProfile& p, MenuEntry& entry) {
    entry.detail = profile_stats(p);
    for (const core::WeaponAbility& ab : p.abilities) entry.help.push_back(weapon_ability_help(ab));
    // D-069: what a random A or D means.
    if (auto h = random_attacks_help(p)) entry.help.push_back(std::move(*h));
    if (auto h = random_damage_help(p)) entry.help.push_back(std::move(*h));
}

// D-037: a whole-unit weapon choice: its stats, and what its abilities do to this volley (core's
// ability_effects through effect_lines, for the selections the engine would make). M63: with `chosen`, the weapon
// described is the chosen one (in a mixed loadout, D-071, the first shot can be another model's own weapon).
void describe(const core::GameState& state, const a::Shoot& shoot, MenuEntry& entry, const ShotChoice* chosen = nullptr) {
    const core::Unit* u = state.find_unit(shoot.unit);
    if (u == nullptr || shoot.shots.empty()) return;
    const auto is_chosen = [&](const core::ShotDeclaration& d) {
        const core::Model* m = core::find_model(state, d.model);
        return m != nullptr && d.weapon_index < m->weapons.size() && m->weapons[d.weapon_index].name == chosen->weapon &&
               d.profile_index == chosen->profile_index && d.target == chosen->target;
    };
    auto it = shoot.shots.begin();
    if (chosen != nullptr) {
        const auto c = std::find_if(shoot.shots.begin(), shoot.shots.end(), is_chosen);
        if (c != shoot.shots.end()) it = c;
    }
    const core::ShotDeclaration& first = *it;
    const core::WeaponProfile* p = profile_at(state, first.model, first.weapon_index, first.profile_index);
    if (p == nullptr) return;
    add_help(*p, entry);
    // The shots with this profile at this target (D-071: a mixed loadout's other models fire other weapons).
    std::vector<core::ShotDeclaration> same;
    for (const core::ShotDeclaration& d : shoot.shots) {
        const core::WeaponProfile* q = profile_at(state, d.model, d.weapon_index, d.profile_index);
        if (q != nullptr && q->name == p->name && d.target == first.target) same.push_back(d);
    }
    const auto selections = core::make_weapon_selections(state, *u, shoot.type, same);
    const core::AttackContext context = core::shooting_context(state, *u, shoot.type);
    entry.effects = effect_lines(*p, selections, context, shoot.type, state.find_unit(first.target));
    entry.chips = roll_chips(state, selections, context, core::WeaponKind::Ranged);
    // D-073: 10.06 / 17.03 and the D-011 cap, with the net modifier gather_attack_batches would give the attacks.
    if (!selections.empty()) {
        // M145 (D-147): the attack's values through core's modifier pipeline.
        const core::AttackValues values =
            core::attack_values(*p, selections.front(), context, state.find_unit(first.target));
        const int net = values.hit.net;
        for (EffectLine& line : hit_modifier_lines(selections, net)) entry.effects.push_back(std::move(line));
        const auto& rules = selections.front().hit_modifier_rules;
        if (std::find(rules.begin(), rules.end(), core::HitModifierRule::EngagedMonsterTarget) != rules.end()) {
            entry.help.push_back(engaged_monster_target_help());
        }
        // M88 (D-089): 13.08, as the selections the engine would make record it.
        const core::Unit* target = state.find_unit(first.target);
        const std::vector<EffectLine> cover =
            cover_lines(selections, values.skill ? std::optional<int>(values.skill->base) : std::nullopt, target);
        if (!cover.empty()) {
            for (const EffectLine& line : cover) entry.effects.push_back(line);
            entry.help.push_back(benefit_of_cover_help());
            // M105 (D-107): 24.33 Stealth's own help when it is the target's.
            if (target != nullptr && core::has_stealth(*target)) {
                entry.help.push_back(unit_ability_help(core::UnitAbility{core::unit_ability::Stealth{}}));
            }
        }
    }
    for (EffectLine& line : random_characteristic_lines(*p)) entry.effects.push_back(std::move(line));  // D-069
    // M153 (D-155): the army rules' modifiers of these attacks, each with its source (core's selection_attack_values).
    if (!selections.empty()) {
        for (EffectLine& line : selection_record_lines(state, selections.front(), context, AttackRoll::All)) {
            entry.effects.push_back(std::move(line));
        }
    }
}

void describe(const core::GameState& state, const a::Fight& fight, core::UnitId target, MenuEntry& entry) {
    std::vector<core::MeleeDeclaration> at_target;
    for (const core::MeleeDeclaration& d : fight.declarations) {
        if (!d.targets.empty() && d.targets.front().unit == target) at_target.push_back(d);
    }
    if (at_target.empty()) return;
    const core::MeleeDeclaration& first = at_target.front();
    const core::WeaponProfile* p = profile_at(state, first.model, first.weapon_index, first.profile_index);
    if (p == nullptr) return;
    add_help(*p, entry);
    std::vector<core::MeleeDeclaration> same;  // the declarations with this profile
    for (const core::MeleeDeclaration& d : at_target) {
        if (d.weapon_index == first.weapon_index && d.profile_index == first.profile_index) same.push_back(d);
    }
    const auto selections = core::make_melee_selections(state, same);
    // M99 (D-101): the unit's own context ([LANCE] after a charge move, 24.21) and the target's keywords ([ANTI], 24.03).
    const core::Unit* attacker = core::find_unit_of_model(state, first.model);
    const core::AttackContext context =
        attacker != nullptr ? core::fighting_context(*attacker) : core::AttackContext{core::AttackType::Fighting, false};
    entry.effects = effect_lines(*p, selections, context, std::nullopt, state.find_unit(target));
    entry.chips = roll_chips(state, selections, context, core::WeaponKind::Melee);
    for (EffectLine& line : random_characteristic_lines(*p)) entry.effects.push_back(std::move(line));  // D-069
    // M153 (D-155): the army rules' modifiers of these attacks, each with its source (core's selection_attack_values).
    if (!selections.empty()) {
        for (EffectLine& line : selection_record_lines(state, selections.front(), context, AttackRoll::All)) {
            entry.effects.push_back(std::move(line));
        }
    }
}

// D-038 / D-045: every click menu ends with Cancel. Its action is never submitted (choose() handles the
// entry first); ResetUnitMove answers none of the decisions a click menu is for.
void add_cancel(std::vector<MenuEntry>& menu) {
    if (menu.empty()) return;
    MenuEntry cancel_entry{"Cancel", a::ResetUnitMove{}};
    cancel_entry.cancel = true;
    menu.push_back(std::move(cancel_entry));
}

// D-190 part 26: a move as the panel's row draws it: "Advance", under it how far ("5\" + D6\""). The whole label stays the
// hover's. The slowest model's M (03.01: each model moves up to its own).
void describe_move(const core::GameState& state, const core::Unit& unit, core::MoveType type, MenuEntry& entry) {
    if (type != core::MoveType::Normal && type != core::MoveType::Advance && type != core::MoveType::FallBack) return;
    std::optional<float> slowest;
    for (const core::Model& m : unit.models) {
        const float mm = m.characteristics.move_mm ? core::model_move(state, unit, m).value_mm : 0.0f;
        slowest = slowest ? std::min(*slowest, mm) : mm;
    }
    if (!slowest) return;
    char text[16];
    std::snprintf(text, sizeof text, "%g\"", static_cast<double>(std::round(core::mm_to_inches(*slowest) * 100.0f) / 100.0f));
    const std::string m = text;
    entry.short_label = type == core::MoveType::Normal    ? "Normal move"
                        : type == core::MoveType::Advance ? "Advance"
                                                          : "Fall back";
    if (type != core::MoveType::Advance) {
        entry.detail = "Up to " + m;
    } else if (const std::optional<core::RecordAdvanceInstead> instead =
                   core::records_in_play(state) ? core::record_advance_instead(state, unit) : std::nullopt) {
        entry.detail = m + " + " + std::to_string(instead->inches) + "\", without a roll";  // D-166 (M160)
    } else if (unit.phase_flags.advance_roll) {
        entry.detail = m + " + " + std::to_string(*unit.phase_flags.advance_roll) + "\", the roll kept";
    } else {
        entry.detail = m + " + D6\", rolled when you pick it";
    }
}

// A menu entry for an action; a shooting type gets its help (D-037), and a MONSTER/VEHICLE unit's Normal or Advance
// move the help for 17.01 (D-073, core's moves_through_non_monster_enemies).
MenuEntry action_entry(const core::GameState& state, const core::GameAction& action) {
    MenuEntry entry{action_label(state, action), action};
    if (const auto* s = std::get_if<a::Shoot>(&action)) entry.help.push_back(shooting_type_help(s->type));
    if (const auto* m = std::get_if<a::StartMove>(&action)) {
        const core::Unit* u = state.find_unit(m->unit);
        if (u != nullptr && std::any_of(u->models.begin(), u->models.end(), [&](const core::Model& model) {
                return core::moves_through_non_monster_enemies(m->move_type, *u, model);
            })) {
            entry.help.push_back(monsters_moving_help());
        }
        if (u != nullptr) describe_move(state, *u, m->move_type, entry);
    }
    return entry;
}

bool contains(const std::vector<core::UnitId>& ids, core::UnitId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

// Same units, in any order.
bool same_set(const std::vector<core::UnitId>& x, const std::vector<core::UnitId>& y) {
    return x.size() == y.size() && std::all_of(x.begin(), x.end(), [&](core::UnitId id) { return contains(y, id); });
}

// The actions the end-phase button submits.
bool is_end_action(const core::GameAction& action) {
    if (const auto* m = std::get_if<a::StartMove>(&action)) return m->move_type == core::MoveType::RemainStationary;
    return std::holds_alternative<a::EndShootStep>(action) || std::holds_alternative<a::EndChargeStep>(action) ||
           std::holds_alternative<a::EndPileIns>(action) || std::holds_alternative<a::EndConsolidations>(action) ||
           std::holds_alternative<a::PassFight>(action);
}

std::string unit_name(const core::GameState& state, core::UnitId id) {
    return unit_display_name(state, id);  // D-065: "Termagants 2" when its side has several units
}

// Look A (D-190): "A", "A and B", "A, B and C" (with `last` "or": "A or B").
std::string listed(const core::GameState& state, const std::vector<core::UnitId>& ids, const char* last) {
    std::string out;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (i > 0) out += i + 1 == ids.size() ? std::string(" ") + last + " " : std::string(", ");
        out += unit_name(state, ids[i]);
    }
    return out;
}
std::string units(const core::GameState& state, const std::vector<core::UnitId>& ids) { return listed(state, ids, "and"); }
std::string units_or(const core::GameState& state, const std::vector<core::UnitId>& ids) {
    return listed(state, ids, "or");
}

}  // namespace

std::optional<core::UnitId> board_unit(const core::GameAction& action) {
    return std::visit(
        [](const auto& x) -> std::optional<core::UnitId> {
            using T = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<T, a::StartMove>) {
                if (x.move_type == core::MoveType::RemainStationary) return std::nullopt;
                return x.unit;
            } else if constexpr (std::is_same_v<T, a::StartConsolidation>) {
                // M150 (D-152): a Normal move instead of consolidating is a panel button, not a board pick.
                if (x.normal_move) return std::nullopt;
                return x.unit;
            } else if constexpr (std::is_same_v<T, a::Shoot> ||
                          std::is_same_v<T, a::DeclareCharge> || std::is_same_v<T, a::StartChargeMove> ||
                          std::is_same_v<T, a::StartPileIn> || std::is_same_v<T, a::SelectToFight>) {
                return x.unit;
            } else {
                return std::nullopt;
            }
        },
        action);
}

BoardInteraction::BoardInteraction(const core::GameState& state, std::vector<core::GameAction> legal)
    : legal_(std::move(legal)) {
    if (!state.pending) return;
    const auto& kind = state.pending->kind;
    namespace d = core::decision;
    if (std::holds_alternative<d::MoveUnits>(kind)) {
        mode_ = Mode::PickActor;
        verb_ = "move";
        end_label_ = "End Movement phase (the rest remain stationary)";
    } else if (std::holds_alternative<d::Shoot>(kind)) {
        mode_ = Mode::PickActor;
        verb_ = "shoot with";
        end_label_ = "End Shooting phase";
    } else if (std::holds_alternative<d::Charge>(kind)) {
        mode_ = Mode::PickActor;
        verb_ = "declare a charge with";
        end_label_ = "End Charge phase";
    } else if (std::holds_alternative<d::SelectUnitToFight>(kind) || std::holds_alternative<d::ForcedFight>(kind)) {
        mode_ = Mode::PickActor;
        verb_ = "fight with";
        end_label_ = "Pass";
        // D-185: the units offered that have nothing to attack.
        for (const core::GameAction& act : legal_) {
            const auto* sel = std::get_if<a::SelectToFight>(&act);
            if (sel == nullptr || contains(idle_fighters_, sel->unit)) continue;
            if (idle_fighter_reason(state, sel->unit)) idle_fighters_.push_back(sel->unit);
        }
    } else if (std::holds_alternative<d::PileIn>(kind)) {
        mode_ = Mode::PickActor;
        verb_ = "pile in with";
        end_label_ = "End pile-in moves";
    } else if (std::holds_alternative<d::Consolidate>(kind)) {
        mode_ = Mode::PickActor;
        verb_ = "consolidate with";
        end_label_ = "End consolidation moves";
    } else if (const auto* c = std::get_if<d::SelectChargeTargets>(&kind)) {
        mode_ = Mode::Targets;
        actor_ = c->unit;
        actor_fixed_ = true;
        target_verb_ = "charge";
    } else if (const auto* o = std::get_if<d::OverrunPileIn>(&kind)) {
        mode_ = Mode::Targets;
        actor_ = o->unit;
        actor_fixed_ = true;
        target_verb_ = "pile in towards";
    } else if (const auto* rc = std::get_if<d::RestoreCoherency>(&kind)) {
        mode_ = Mode::RemoveModel;  // D-042
        actor_ = rc->unit;
        actor_fixed_ = true;
    } else if (const auto* oc = std::get_if<d::OrderCasualties>(&kind)) {
        mode_ = Mode::PickCasualties;  // D-051 (reached only with automatic allocation off, D-038)
        actor_ = oc->target;
        actor_fixed_ = true;
        picks_.emplace(state, oc->target);
        default_order_ = CasualtyPlan(state, oc->target).action();
    } else if (const auto* m = std::get_if<d::MoveModels>(&kind)) {
        mode_ = Mode::Moving;
        actor_ = m->unit;
        actor_fixed_ = true;
    } else if (const auto* f = std::get_if<d::DeclareMeleeAttacks>(&kind)) {
        // D-032: click the enemy unit to attack, then a melee weapon (or Custom...).
        mode_ = Mode::Melee;
        actor_ = f->unit;
        actor_fixed_ = true;
        melee_.emplace(state, f->unit);
    } else if (const auto* sn = std::get_if<d::SnapShoot>(&kind)) {
        // D-159: 15.08 Fire Overwatch's unit shoots on the board like any shooter (click a target, then a weapon),
        // its one answer being the snap Shoot template (D-097); the shooter is fixed.
        mode_ = Mode::Shoot;
        actor_ = sn->unit;
        actor_fixed_ = true;
        shot_.emplace(state, sn->unit, core::ShootingType::Snap);
        shot_->fire_every_weapon();
    } else if (const auto* rs = std::get_if<d::RuleShoot>(&kind)) {
        // M169 (D-176): a rule's shooting (Guns Blazing, D-175) on the board as Fire Overwatch's: the shooter is fixed,
        // its plan (the first shooting type the engine offers) only at the rule's one target.
        for (const core::GameAction& act : legal_) {
            const auto* t = std::get_if<a::Shoot>(&act);
            if (t == nullptr || t->unit != rs->unit || !t->shots.empty()) continue;
            mode_ = Mode::Shoot;
            actor_ = rs->unit;
            actor_fixed_ = true;
            shot_.emplace(state, rs->unit, t->type);
            shot_->fire_every_weapon();
            break;
        }
    } else if (const auto* e = std::get_if<d::SelectModelAndEnemy>(&kind)) {
        // D-100 (M98): 15.05 / 15.06's selection: click an enemy unit (optionally a model of the unit first).
        mode_ = Mode::PickEffect;
        actor_ = e->unit;
        actor_fixed_ = true;
    }
    base_mode_ = mode_;
}

std::vector<core::GameAction> BoardInteraction::actions_of(core::UnitId unit) const {
    std::vector<core::GameAction> out;
    for (const core::GameAction& action : legal_) {
        if (board_unit(action) == unit) out.push_back(action);
    }
    return out;
}

std::vector<core::action::SelectModelAndEnemy> BoardInteraction::effect_pairs() const {
    std::vector<a::SelectModelAndEnemy> out;
    for (const core::GameAction& action : legal_) {
        if (const auto* s = std::get_if<a::SelectModelAndEnemy>(&action)) out.push_back(*s);
    }
    return out;
}

std::optional<core::GameAction> BoardInteraction::effect_answer(core::UnitId enemy) const {
    const std::vector<a::SelectModelAndEnemy> pairs = effect_pairs();
    if (effect_model_) {
        for (const a::SelectModelAndEnemy& p : pairs) {
            if (p.enemy == enemy && p.model == *effect_model_) return p;
        }
        return std::nullopt;
    }
    for (const a::SelectModelAndEnemy& p : pairs) {
        if (p.enemy == enemy) return p;  // the first legal model for it, as the bar's button (effect_choices)
    }
    return std::nullopt;
}

std::vector<EffectChoice> BoardInteraction::effect_buttons(const core::GameState& state) const {
    if (mode_ != Mode::PickEffect) return {};
    return effect_choices(state, effect_model_);
}

std::optional<std::string> BoardInteraction::effect_refusal(const core::GameState& state, core::UnitId unit) const {
    if (mode_ != Mode::PickEffect || unit == actor_ || clickable(unit)) return std::nullopt;
    return effect_refusal_text(state, unit, effect_model_);
}

std::vector<core::UnitId> BoardInteraction::target_options() const {
    std::vector<core::UnitId> out;
    if (!actor_) return out;
    for (const core::GameAction& action : actions_of(*actor_)) {
        if (const auto* t = targets_of(action)) {
            for (const core::UnitId id : *t) {
                if (!contains(out, id)) out.push_back(id);
            }
        }
    }
    return out;
}

bool BoardInteraction::clickable(core::UnitId unit) const {
    switch (mode_) {
        case Mode::Inactive:
            return false;
        case Mode::PickActor:
            return !actions_of(unit).empty();
        case Mode::Shoot: {
            if (unit == actor_ || !actions_of(unit).empty()) return true;
            const auto choices = shot_->choices();
            return std::any_of(choices.begin(), choices.end(), [&](const ShotChoice& c) { return c.target == unit; });
        }
        case Mode::Targets:
            return (unit == actor_ && !actor_fixed_) || contains(target_options(), unit);
        case Mode::Moving:
        case Mode::CustomShot:
        case Mode::CustomMelee:
        case Mode::RemoveModel:
            return unit == actor_;
        case Mode::PickCasualties:
            return unit == actor_ && picks_ && !picks_->done();
        case Mode::Melee: {
            const auto choices = melee_->choices();
            return std::any_of(choices.begin(), choices.end(), [&](const MeleeChoice& c) { return c.target == unit; });
        }
        case Mode::PickEffect:
            // D-100: the actor (to choose its model), and the enemy units of the answers (the chosen model's only).
            return unit == actor_ || effect_answer(unit).has_value();
    }
    return false;
}

bool BoardInteraction::waiting_for_click() const {
    switch (mode_) {
        case Mode::PickActor:
            return std::any_of(legal_.begin(), legal_.end(),
                               [](const core::GameAction& action) { return board_unit(action).has_value(); });
        case Mode::Shoot:
        case Mode::Targets:
        case Mode::Melee:
        case Mode::RemoveModel:
        case Mode::PickEffect:
            return true;
        case Mode::PickCasualties:
            return picks_ && !picks_->done();
        case Mode::Inactive:
        case Mode::Moving:
        case Mode::CustomShot:
        case Mode::CustomMelee:
            return false;
    }
    return false;
}

bool BoardInteraction::greyed(core::UnitId unit) const {
    if (waiting_for_click()) return !clickable(unit);
    return mode_ == Mode::PickActor;  // nothing left to pick: everything is grey
}

std::string BoardInteraction::prompt(const core::GameState& state) const {
    if (mode_ == Mode::Shoot && actor_) return "Pick a target for the " + unit_name(state, *actor_);
    if (mode_ == Mode::Targets && !targets_.empty()) {
        // Look A (D-190, Joe's playtest): once a target is picked the line says so, instead of still asking for one.
        const std::string chosen = units(state, targets_);
        // The button's label starts with the move: "Charge ...", "Pile in: ...", "Consolidate: ...".
        if (confirm()) {
            if (target_verb_ == "charge") return chosen + ": press Charge to declare";
            const bool pile_in = target_verb_.rfind("pile in", 0) == 0;
            return chosen + ": press " + (pile_in ? "Pile in" : "Consolidate") + " to confirm";
        }
        return "Chosen: " + chosen;
    }
    if (mode_ == Mode::Targets) return "Pick the enemy units to " + target_verb_;
    if (mode_ == Mode::Melee && actor_) return "Pick a target for the " + unit_name(state, *actor_) + "'s attacks";
    if (mode_ == Mode::PickEffect) return effect_headline(state);  // D-100: "Explosives: pick the enemy unit (15.05)"
    if ((mode_ == Mode::CustomShot || mode_ == Mode::CustomMelee) && actor_) {
        std::string text = (mode_ == Mode::CustomShot ? "Custom shot: " : "Custom fight: ") + unit_name(state, *actor_);
        if (custom_target_) text += " at " + unit_name(state, *custom_target_);
        return text;
    }
    return "";
}

std::string BoardInteraction::hint(const core::GameState& state) const {
    switch (mode_) {
        case Mode::Inactive:
            return "";
        case Mode::PickActor: {
            // M110 (D-112): units in strategic reserves have no place on the board: their buttons set them up.
            const bool reserves = std::any_of(legal_.begin(), legal_.end(), [](const core::GameAction& a) {
                return std::holds_alternative<a::DeployUnit>(a);
            });
            if (!waiting_for_click()) {
                if (reserves) {
                    return "No units on the battlefield left to " + verb_ +
                           ". Bring in a unit from reserves below, or leave it there.";
                }
                return "No units left to " + verb_ + ".";
            }
            if (reserves) {
                return "Click a unit to " + verb_ +
                       ", or bring one in from reserves below.";
            }
            return "Click a unit to " + verb_ + ".";
        }
        case Mode::Shoot: {
            const std::string name = unit_name(state, *actor_);
            const auto choices = shot_->choices();
            if (actor_fixed_ && shot_->type() != core::ShootingType::Snap) {
                // M169 (D-176): a rule's shooting (Guns Blazing, D-175) at its one target, which it can decline.
                if (choices.empty()) return name + " has no weapon that can shoot its rule's target: decline the shooting.";
                return "Click the rule's target for the " + name + ", then pick a weapon (or Custom... to choose per "
                       "model), or decline the shooting.";
            }
            if (actor_fixed_) {  // D-159: Fire Overwatch's snap shooting (15.08, 15.09)
                if (choices.empty()) return name + " has no target it can snap shoot at: its stratagem ends unused.";
                return "Fire Overwatch: click a target for the " + name + ", then pick a weapon (or Custom... to "
                       "choose per model). Snap shooting hits only on an unmodified 6 (15.09).";
            }
            if (no_shots_) {  // M210 (D-240)
                // M211b (D-244): the marker's own button named, and why the missile isn't among the weapons.
                const std::string marker = marker_only_label(state, *actor_);
                std::string text = choices.empty() ? name + " has no target in range. Press \"" + marker + "\" to shoot with "
                                                            "no weapon and set where its missile will land."
                                                   : "Click an enemy to fire at, or press \"" + marker + "\" to shoot "
                                                     "with no weapon.";
                if (const std::optional<std::string> why = warhead_refusal(state, *actor_, shot_->type())) {
                    text += " Its missile can't be fired now: " + *why + ".";
                }
                return text + " Click it again to pick another unit.";
            }
            if (choices.empty()) return name + " has no target in range. Click it again to pick another unit.";
            return "Click an enemy to fire at. Click the " + name + " again to pick another unit.";
        }
        case Mode::CustomShot:
            return "Choose each model's weapon and target, then Shoot. Esc or Back returns to picking a target.";
        case Mode::Melee:
            return "Click an enemy unit it is fighting.";
        case Mode::CustomMelee:
            return "Choose each model's melee weapon and target (every model that can fight must), then Fight. "
                   "Esc or Back returns to picking a target.";
        case Mode::Targets: {
            if (targets_.empty()) return "Click the enemy units to " + target_verb_ + ".";
            // Look A (D-190): what else can be added, by name, and how to take one back.
            std::string text;
            const std::vector<core::UnitId> more = addable_targets();
            if (!more.empty()) text = "You can also add " + units_or(state, more) + ": click it before you declare. ";
            text += "Click a chosen unit again to drop it.";
            return text;
        }
        case Mode::Moving:
            return "Drag the models (or the yellow diamond, for the whole unit) to move them, then commit the move.";
        case Mode::RemoveModel: {
            const std::string name = unit_name(state, *actor_);
            if (chosen_model_) {
                return "Model " + std::to_string(chosen_model_->v) + " of the " + name +
                       " will be removed. Click another model to change it, or confirm.";
            }
            return "The " + name + " is out of coherency (03.03 Regaining Coherency): click a model to remove, "
                   "then confirm.";
        }
        case Mode::PickEffect: {
            // D-100 (M98): what to click, then what the dice do.
            const std::string name = unit_name(state, *actor_);
            const auto* d = state.pending ? std::get_if<core::decision::SelectModelAndEnemy>(&state.pending->kind)
                                          : nullptr;
            const bool explosives = d != nullptr && d->stratagem == core::Stratagem::Explosives;
            const std::string verb = explosives ? "throws" : "rolls";
            const std::string target = explosives ? "the enemy unit to throw at" : "the engaged enemy unit";
            const std::string dice = explosives ? "Six D6: each 4+ is a mortal wound."
                                                : "A D6 per point of the model's T: each 5+ is a mortal wound on the enemy "
                                                  "unit, each 1 one on your unit (at most 6 each).";
            if (effect_model_) {
                return "Model " + std::to_string(effect_model_->v) + " of the " + name + " " + verb + ": click " + target +
                       ". Click the model again, or Esc, to drop it. " + dice;
            }
            const std::string who = explosives ? "the first model of the " + name + " that can throw at it throws"
                                               : "the first model of the " + name + " engaged with it rolls";
            return "Click " + target + " (" + who + "), or first click the model that " + verb + ". " + dice;
        }
        case Mode::PickCasualties: {
            const std::string name = unit_name(state, *actor_);
            if (!picks_ || !picks_->preview()) return "";
            const core::CasualtyPreview& p = *picks_->preview();
            // D-069: a random D is rolled when the casualties are confirmed; the preview shows the most it can do.
            const std::string random = p.random_damage ? core::to_string(*p.random_damage) : std::string();
            if (picks_->done()) {
                std::string text = "Every casualty of the " + name + " is picked. Confirm them, or Undo pick to change.";
                if (p.random_damage) text += " The " + random + " damage is rolled when you confirm.";
                return text;
            }
            const int d = p.next_damage.value_or(1);
            std::string damage = d == 1 ? std::string("damage") : std::to_string(d) + " damage";
            if (p.random_damage) damage = random + " damage (up to " + std::to_string(d) + ")";
            // D-058 (M47): or the default order, which keeps the picks so far.
            std::string text = "Click the model of the " + name + " that takes the next " + damage +
                               " (05.04 / 06.02), or use the default order" +
                               (picks_->picks().empty() ? "" : " for the rest") +
                               ". A picked model keeps taking the damage forced onto it.";
            if (p.options.size() == 1) text += " Only one model can take it.";
            // D-069: after a lower roll the model before may survive and take this attack instead.
            if (p.next_provisional()) text += " Thin rings are provisional.";
            return text;
        }
    }
    return "";
}

bool BoardInteraction::idle_fighter(core::UnitId unit) const { return contains(idle_fighters_, unit); }

std::optional<std::string> idle_fighter_reason(const core::GameState& state, core::UnitId unit) {
    if (!state.pending || !std::holds_alternative<core::decision::SelectUnitToFight>(state.pending->kind)) {
        return std::nullopt;
    }
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr || !core::eligible_to_fight(state, *u) || core::is_engaged(state, *u)) return std::nullopt;
    if (!core::pile_in_target_options(state, *u).empty()) return std::nullopt;  // an overrun pile-in can reach one
    return std::string("Nothing to attack: not engaged, and no enemy unit within 5\" to pile in towards. Selecting it "
                       "uses your go; Pass waits for an enemy unit to come close (12.04, Appendix).");
}

bool BoardInteraction::model_dimmed(core::UnitId unit, core::ModelId model) const {
    if (mode_ == Mode::PickActor && idle_fighter(unit)) return true;  // D-185
    if (mode_ == Mode::PickEffect) {
        // D-100: a model of the actor in no legal answer can't be chosen.
        if (unit != actor_) return false;
        const std::vector<a::SelectModelAndEnemy> pairs = effect_pairs();
        return std::none_of(pairs.begin(), pairs.end(), [&](const a::SelectModelAndEnemy& p) { return p.model == model; });
    }
    if (mode_ != Mode::PickCasualties || unit != actor_ || !picks_ || picks_->done()) return false;
    return !picks_->can_pick(model);
}

void BoardInteraction::undo_pick(const core::GameState& state) {
    if (picks_) picks_->undo_pick(state);
}

bool keep_selection(std::optional<core::UnitId> selected, std::optional<core::UnitId> actor,
                    std::optional<core::UnitId> moving, std::optional<core::UnitId> menu_unit) {
    if (!selected) return false;
    return selected == actor || selected == moving || selected == menu_unit;
}

ClickResult BoardInteraction::click_model(const core::GameState& state, core::UnitId unit, core::ModelId model) {
    if (mode_ == Mode::PickCasualties) {
        if (unit == actor_ && picks_) picks_->pick(state, model);  // D-051: ignored unless it may be picked
        return {};
    }
    if (mode_ == Mode::PickEffect) {
        if (unit != actor_) return click(state, unit);  // an enemy unit: its answer
        // D-100: a model of the actor chooses it (a second click drops it); a model in no answer does nothing.
        if (model_dimmed(unit, model)) return {};
        if (effect_model_ == model) {
            effect_model_.reset();
        } else {
            effect_model_ = model;
        }
        return {};
    }
    if (mode_ != Mode::RemoveModel) return click(state, unit);
    if (!clickable(unit)) return {};
    for (const core::GameAction& action : legal_) {
        const auto* r = std::get_if<a::RemoveModelForCoherency>(&action);
        if (r != nullptr && r->unit == unit && r->model == model) chosen_model_ = model;
    }
    return {};
}

ClickResult BoardInteraction::click(const core::GameState& state, core::UnitId unit) {
    if (!clickable(unit)) return {};
    switch (mode_) {
        case Mode::Inactive:
        case Mode::Moving:
        case Mode::CustomShot:
        case Mode::CustomMelee:
        case Mode::RemoveModel:  // models are clicked one at a time (click_model)
        case Mode::PickCasualties:
            return {};
        case Mode::Melee:
            return melee_menu(state, unit);
        case Mode::PickEffect: {
            if (unit == actor_) return {};  // its models are clicked one at a time (click_model)
            const std::optional<core::GameAction> answer = effect_answer(unit);  // D-100
            if (!answer) return {};
            return ClickResult{answer, {}};
        }
        case Mode::PickActor:
            return pick_actor(state, unit);
        case Mode::Shoot: {
            if (unit == actor_) {
                if (!actor_fixed_) cancel();  // click the shooter again: pick another unit (D-159: not a fixed one)
                return {};
            }
            if (!actions_of(unit).empty()) return pick_actor(state, unit);  // another friendly shooter
            // A target: one entry per weapon choice that can reach it (D-001: the whole unit by default).
            ClickResult result;
            std::optional<std::size_t> safe;  // the first entry whose choice isn't [HAZARDOUS] or [ONE SHOT]
            for (const ShotChoice& c : shot_->choices()) {
                if (c.target != unit) continue;
                ShotPlan plan = *shot_;
                plan.set_default(c);
                const a::Shoot shoot = plan.expand();
                if (shoot.shots.empty()) continue;
                std::string profile;
                bool held = false;
                for (const ShotOption& o : plan.options()) {
                    if (o.weapon != c.weapon || o.declaration.profile_index != c.profile_index) continue;
                    profile = o.profile;
                    held = o.hazardous || o.one_shot;
                }
                // Profile names usually include the weapon ("Bolt Rifle - Focused Fire").
                std::string label = c.weapon;
                if (profile.rfind(c.weapon, 0) == 0) {
                    label = profile;
                } else if (!profile.empty()) {
                    label += " (" + profile + ")";
                }
                // Models, not declarations: in a mixed loadout a model can fire several weapons (D-071).
                std::size_t at = 0;
                // D-185: where the unit's other models fire (D-001, D-031: the whole unit shoots by default), as
                // (weapon, target) with a count of models, in the order first met.
                std::vector<std::pair<std::pair<std::string, core::UnitId>, std::size_t>> elsewhere;
                for (const core::ModelId m : unit_models(state, plan.unit())) {
                    const std::vector<core::ShotDeclaration> ds = plan.declarations_for(m);
                    if (ds.empty()) continue;
                    // Every declaration of the model: a model without the chosen weapon fires each of its own
                    // (ShotPlan::own_weapons), each possibly at another unit, and every one of them is named.
                    bool chosen = false;
                    std::vector<std::pair<std::string, core::UnitId>> mine;  // this model's other shots, once each
                    for (const core::ShotDeclaration& d : ds) {
                        const auto o = std::find_if(plan.options().begin(), plan.options().end(),
                                                    [&](const ShotOption& x) { return x.declaration == d; });
                        if (o == plan.options().end()) continue;
                        if (o->weapon == c.weapon && d.profile_index == c.profile_index && d.target == c.target) {
                            chosen = true;
                            continue;
                        }
                        const std::pair<std::string, core::UnitId> key{o->weapon, d.target};
                        if (std::find(mine.begin(), mine.end(), key) == mine.end()) mine.push_back(key);
                    }
                    if (chosen) ++at;
                    for (const auto& key : mine) {
                        const auto it = std::find_if(elsewhere.begin(), elsewhere.end(),
                                                     [&](const auto& e) { return e.first == key; });
                        if (it == elsewhere.end()) {
                            elsewhere.push_back({key, 1});
                        } else {
                            ++it->second;
                        }
                    }
                }
                const std::string weapon_label = label;
                label += ": " + std::to_string(at) + (at == 1 ? " model" : " models");
                // "(+2 with Havoc lascannon at Screamer-killer 7)": the target named, so no shot goes where the player
                // didn't look.
                std::string rest;
                for (const auto& [key, n] : elsewhere) {
                    rest += (rest.empty() ? "" : "; ") + std::string("+") + std::to_string(n) + " with " + key.first +
                            " at " + (key.second == unit ? std::string("the same unit") : unit_player_name(state, key.second));
                }
                if (!rest.empty()) label += " (" + rest + ")";
                MenuEntry entry{label, shoot};
                entry.short_label = weapon_label + " \u00d7" + std::to_string(at);
                entry.with = rest;
                entry.choice = c;
                entry.target = unit;  // D-160: the target whose expected outcome the client adds
                describe(state, shoot, entry, &c);
                if (!held && !safe) safe = result.menu.size();
                result.menu.push_back(std::move(entry));
            }
            // D-031: per-model weapons and targets are chosen after the target, starting from the first weapon, but not
            // from a [HAZARDOUS] or [ONE SHOT] weapon the player hasn't picked (D-071, D-190 part 29) when there is another.
            if (!result.menu.empty()) {
                MenuEntry custom{"Custom...", result.menu[safe.value_or(0)].action, true};
                custom.target = unit;  // D-190 part 29: the first model may fire elsewhere, so the shots don't tell it
                result.menu.push_back(std::move(custom));
            }
            add_cancel(result.menu);
            return result;
        }
        case Mode::Targets: {
            if (unit == actor_) {
                cancel();
                return {};
            }
            if (contains(targets_, unit)) {
                targets_.erase(std::find(targets_.begin(), targets_.end(), unit));
                return {};
            }
            targets_.push_back(unit);
            // Submit once the choice matches an option that no bigger option extends.
            const auto match = confirm();
            const auto options = actions_of(*actor_);
            const bool bigger = std::any_of(options.begin(), options.end(), [&](const core::GameAction& o) {
                const auto* t = targets_of(o);
                return t != nullptr && t->size() > targets_.size() &&
                       std::all_of(targets_.begin(), targets_.end(), [&](core::UnitId id) { return contains(*t, id); });
            });
            if (match && !bigger) return ClickResult{match, {}};
            return {};
        }
    }
    return {};
}

ClickResult BoardInteraction::pick_actor(const core::GameState& state, core::UnitId unit) {
    const std::vector<core::GameAction> actions = actions_of(unit);
    if (actions.empty()) return {};
    if (std::holds_alternative<a::Shoot>(actions.front())) {
        if (actions.size() == 1) return choose(state, actions.front());
        ClickResult result;  // several shooting types: pick one first
        for (const core::GameAction& action : actions) result.menu.push_back(action_entry(state, action));
        add_cancel(result.menu);
        return result;
    }
    if (const auto* c = std::get_if<a::StartConsolidation>(&actions.front()); c != nullptr && c->objective) {
        // M90 (D-091): an Objective Consolidation selects an objective, not enemy units: with one in range it starts
        // at once, with several a menu names them (with Cancel).
        if (actions.size() == 1) return ClickResult{actions.front(), {}};
        ClickResult result;
        for (const core::GameAction& action : actions) result.menu.push_back(action_entry(state, action));
        add_cancel(result.menu);
        return result;
    }
    if (targets_of(actions.front()) != nullptr) {
        // Pile-in / consolidation: an engaged unit has one set of targets, so it starts at once.
        const bool one_set = std::all_of(actions.begin(), actions.end(), [&](const core::GameAction& action) {
            return same_set(*targets_of(action), *targets_of(actions.front()));
        });
        if (one_set) return ClickResult{actions.front(), {}};
        target_verb_ =
            std::holds_alternative<a::StartPileIn>(actions.front()) ? "pile in towards" : "consolidate towards";
        return start_targets(unit);
    }
    if (std::holds_alternative<a::StartMove>(actions.front())) {
        // D-038: always a menu for a move, even with one move type (an engaged unit's Fall Back makes a
        // Desperate Escape roll as soon as it is chosen), with Cancel at the end.
        ClickResult result;
        for (const core::GameAction& action : actions) result.menu.push_back(action_entry(state, action));
        add_cancel(result.menu);
        return result;
    }
    // D-045: declaring a charge makes the charge roll at once (11.02), so it is asked, as a move is.
    const bool rolls = std::holds_alternative<a::DeclareCharge>(actions.front());
    if (actions.size() == 1 && !rolls) return ClickResult{actions.front(), {}};
    ClickResult result;
    for (const core::GameAction& action : actions) result.menu.push_back(action_entry(state, action));
    add_cancel(result.menu);
    return result;
}

ClickResult BoardInteraction::start_targets(core::UnitId unit) {
    actor_ = unit;
    targets_.clear();
    mode_ = Mode::Targets;
    return {};
}

std::optional<core::action::Shoot> BoardInteraction::shooter() const {
    if (!shot_ || !actor_ || (mode_ != Mode::Shoot && mode_ != Mode::CustomShot)) return std::nullopt;
    return a::Shoot{*actor_, shot_->type(), {}};
}

ClickResult BoardInteraction::aim_again(const core::GameState& state, const core::action::Shoot& shooter,
                                        core::UnitId target) {
    const core::GameAction same = shooter;
    if (!shooter.shots.empty() || std::find(legal_.begin(), legal_.end(), same) == legal_.end()) return {};
    (void)choose(state, same);
    return click(state, target);
}

ClickResult BoardInteraction::choose(const core::GameState& state, const core::GameAction& action) {
    if (const auto* s = std::get_if<a::Shoot>(&action); s != nullptr && s->shots.empty()) {
        actor_ = s->unit;  // a shooting template: this unit shoots; now pick a target
        shot_.emplace(state, s->unit, s->type);
        shot_->fire_every_weapon();
        // M210 (D-240, LA4): a unit with a rule used "in addition to resolving its ranged attacks" may shoot nothing.
        const core::Unit* u = state.find_unit(s->unit);
        no_shots_ = u != nullptr && core::places_target_marker(state, *u);
        targets_.clear();
        mode_ = Mode::Shoot;
        return {};
    }
    return ClickResult{action, {}};
}

ClickResult BoardInteraction::melee_menu(const core::GameState& state, core::UnitId unit) const {
    // D-032: one entry per melee weapon choice at the clicked target, then "Custom...". A model that can't
    // reach that target still fights with its first option (D-021), which the label counts separately.
    ClickResult result;
    for (const MeleeChoice& c : melee_->choices()) {
        if (c.target != unit) continue;
        MeleePlan plan = *melee_;
        plan.set_default(c);
        const a::Fight fight = plan.expand();
        if (fight.declarations.empty()) continue;
        std::size_t at = 0;
        std::string profile;
        for (const MeleeOption& o : plan.options()) {
            if (o.weapon != c.weapon || o.declaration.profile_index != c.profile_index ||
                o.declaration.targets.front().unit != unit) {
                continue;
            }
            profile = o.profile;
            if (plan.declaration_for(o.declaration.model) == o.declaration) ++at;
        }
        std::string label = c.weapon;
        if (profile.rfind(c.weapon, 0) == 0) {
            label = profile;
        } else if (!profile.empty()) {
            label += " (" + profile + ")";
        }
        const std::string weapon_label = label;
        label += ": " + std::to_string(at) + (at == 1 ? " model" : " models");
        // Models, not declarations: a model with [EXTRA ATTACKS] weapons declares those too (24.11, D-071).
        std::size_t fighting = 0;
        for (const core::ModelId m : unit_models(state, plan.unit())) fighting += plan.declaration_for(m) ? 1 : 0;
        if (const std::size_t other = fighting - at; other > 0) {
            label += " (+" + std::to_string(other) + " at another target)";
        }
        MenuEntry entry{label, fight};
        entry.short_label = weapon_label + " \u00d7" + std::to_string(at);
        entry.target = unit;  // D-160
        describe(state, fight, unit, entry);
        result.menu.push_back(std::move(entry));
    }
    if (!result.menu.empty()) {
        // The custom entry's action starts the editor: the first entry's declarations at the clicked target.
        a::Fight seed = std::get<a::Fight>(result.menu.front().action);
        std::erase_if(seed.declarations,
                      [&](const core::MeleeDeclaration& d) { return d.targets.front().unit != unit; });
        result.menu.push_back(MenuEntry{"Custom...", seed, true});
    }
    add_cancel(result.menu);
    return result;
}

AttackPrompt attack_prompt(const core::GameState& state, const MenuEntry& entry) {
    std::optional<core::UnitId> attacker;
    if (const auto* shoot = std::get_if<a::Shoot>(&entry.action)) attacker = shoot->unit;
    if (const auto* fight = std::get_if<a::Fight>(&entry.action)) attacker = fight->unit;
    if (!attacker || !entry.target || entry.short_label.empty() || entry.custom || entry.cancel) return {};
    return {unit_player_name(state, *attacker) + ": ",
            entry.short_label + " at " + unit_player_name(state, *entry.target) + "."};
}

ClickResult BoardInteraction::choose(const core::GameState& state, const MenuEntry& entry) {
    if (entry.cancel) {
        // D-045: on a target's weapon menu, Cancel only closes it (still picking a target for the same
        // shooter or fighter); on a unit's menu it drops the unit.
        if (mode_ == Mode::PickActor) cancel();
        return {};
    }
    if (const auto* f = std::get_if<a::Fight>(&entry.action);
        entry.custom && f != nullptr && !f->declarations.empty() && mode_ == Mode::Melee && melee_) {
        // D-032: a copy of the fighter's plan starting from the entry's weapon at its target.
        MeleePlan plan = *melee_;
        const core::MeleeDeclaration& first = f->declarations.front();
        for (const MeleeOption& o : plan.options()) {
            if (o.declaration == first) {
                plan.set_default(MeleeChoice{o.weapon, first.profile_index, first.targets.front().unit});
                break;
            }
        }
        custom_target_ = first.targets.front().unit;
        custom_melee_ = std::move(plan);
        mode_ = Mode::CustomMelee;
        return {};
    }
    const auto* s = std::get_if<a::Shoot>(&entry.action);
    if (!entry.custom || s == nullptr || s->shots.empty() || mode_ != Mode::Shoot || !shot_) {
        return choose(state, entry.action);
    }
    // D-031: a copy of the shooter's plan whose unit-wide choice is the entry's weapon at its target; the
    // panel edits each model's choice on it. shot_ stays as it was, for going back.
    // Its first shot at the unit clicked: the first model may be one that can't reach it and fires elsewhere.
    const auto there = std::find_if(s->shots.begin(), s->shots.end(),
                                    [&](const core::ShotDeclaration& d) { return !entry.target || d.target == *entry.target; });
    const core::ShotDeclaration& first = there != s->shots.end() ? *there : s->shots.front();
    ShotPlan plan = *shot_;
    if (entry.choice) plan.set_default(*entry.choice);
    for (const ShotOption& o : plan.options()) {
        if (!entry.choice && o.declaration == first) {
            const ShotChoice choice{o.weapon, o.declaration.profile_index, o.declaration.target};
            // Only [HAZARDOUS] or [ONE SHOT] weapons reach it: they hold fire until the player picks them.
            if (o.hazardous || o.one_shot) {
                plan.aim_only(choice);
            } else {
                plan.set_default(choice);
            }
            break;
        }
    }
    custom_ = std::move(plan);
    custom_target_ = entry.choice ? entry.choice->target : first.target;
    mode_ = Mode::CustomShot;
    return {};
}

void BoardInteraction::cancel() {
    targets_.clear();
    chosen_model_.reset();
    effect_model_.reset();  // D-100: back to the first model that can
    custom_.reset();
    custom_melee_.reset();
    custom_target_.reset();
    if (mode_ == Mode::CustomShot) {
        mode_ = Mode::Shoot;  // back to picking a target for the same shooter, with nothing customised
        return;
    }
    if (mode_ == Mode::CustomMelee) {
        mode_ = Mode::Melee;
        return;
    }
    if (!actor_fixed_) {
        shot_.reset();  // D-159: a fixed shooter (Fire Overwatch) keeps its plan and goes on picking a target
        actor_.reset();
    }
    mode_ = base_mode_;
}

std::optional<EndPhase> BoardInteraction::end_phase() const {
    if (end_label_.empty() || custom_editor()) return std::nullopt;
    EndPhase end{end_label_, {}};
    for (const core::GameAction& action : legal_) {
        if (is_end_action(action)) end.actions.push_back(action);
    }
    if (end.actions.empty()) return std::nullopt;
    return end;
}

std::vector<core::GameAction> BoardInteraction::step_buttons() const {
    std::vector<core::GameAction> out;
    if (custom_editor()) return out;  // the panel's Back and Shoot / Fight only (D-031, D-032)
    if (mode_ == Mode::RemoveModel) return out;  // D-042: a model is clicked, then confirmed
    if (mode_ == Mode::PickEffect) return out;   // D-100: the selection's buttons are effect_buttons
    if (mode_ == Mode::Shoot && actor_fixed_) {
        // M169 (D-176): a rule's shooting (D-175's RuleShoot) keeps its decline ("can"), whatever its targets.
        for (const core::GameAction& action : legal_) {
            if (std::holds_alternative<a::DeclineRuleShooting>(action)) out.push_back(action);
        }
        if (!out.empty()) return out;
        // D-159: Fire Overwatch with no target the shooter can reach: the snap Shoot with no shots ends it.
        if (shot_ && shot_->choices().empty()) out.push_back(core::action::Shoot{*actor_, shot_->type(), {}});
        return out;
    }
    if (mode_ == Mode::Shoot && no_shots_ && shot_) {
        out.push_back(core::action::Shoot{*actor_, shot_->type(), {}});  // M210 (D-240): its marker alone
    }
    if (mode_ == Mode::PickCasualties) {  // D-051: or skip the picking with the default order (D-058)
        if (picks_ && !picks_->picks().empty()) {
            // M47: finish from the picks so far: the picks, then the default order for the rest.
            if (!picks_->done()) out.push_back(picks_->action());
        } else if (default_order_) {
            out.push_back(*default_order_);
        }
        return out;
    }
    for (const core::GameAction& action : legal_) {
        // M110 (D-112): a DeployUnit template in Move Units is an ingress move by hand (the client's placement editor).
        if ((core::is_template(action) && !std::holds_alternative<a::DeployUnit>(action)) || board_unit(action)) continue;
        if (!end_label_.empty() && is_end_action(action)) continue;  // the end-phase button covers it
        out.push_back(action);
    }
    return out;
}

std::string BoardInteraction::default_order_label() const {
    return picks_ && !picks_->picks().empty() ? "Default order for the rest" : "Use default order";
}

std::optional<core::GameAction> BoardInteraction::confirm() const {
    if (mode_ == Mode::RemoveModel) {
        if (!chosen_model_ || !actor_) return std::nullopt;
        return a::RemoveModelForCoherency{*actor_, *chosen_model_};  // D-042
    }
    if (mode_ == Mode::PickCasualties) {
        if (!picks_ || !picks_->done()) return std::nullopt;
        return picks_->action();  // D-051: the picks, then the rest of the unit
    }
    if (mode_ != Mode::Targets || targets_.empty() || !actor_) return std::nullopt;
    for (const core::GameAction& action : actions_of(*actor_)) {
        if (const auto* t = targets_of(action); t != nullptr && same_set(*t, targets_)) return action;
    }
    return std::nullopt;
}

std::vector<core::UnitId> BoardInteraction::addable_targets() const {
    std::vector<core::UnitId> out;
    if (mode_ != Mode::Targets || targets_.empty() || !actor_) return out;
    for (const core::GameAction& action : actions_of(*actor_)) {
        const auto* t = targets_of(action);
        if (t == nullptr || t->size() <= targets_.size()) continue;
        if (!std::all_of(targets_.begin(), targets_.end(), [&](core::UnitId id) { return contains(*t, id); })) continue;
        for (const core::UnitId id : *t) {
            if (!contains(targets_, id) && !contains(out, id)) out.push_back(id);
        }
    }
    return out;
}

std::optional<core::GameAction> marker_click(const core::GameState& state, core::Position at) {
    if (!state.pending || !std::holds_alternative<core::decision::PlaceMarker>(state.pending->kind)) return std::nullopt;
    return core::GameAction{core::action::PlaceMarker{core::Position{at.x, at.y, 0.0f}}};
}

}  // namespace wh40k::client
