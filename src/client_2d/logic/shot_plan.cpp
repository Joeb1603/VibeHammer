#include "shot_plan.hpp"

#include <algorithm>
#include <utility>

#include "core/model/keywords.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

// The names of a model's ranged weapons, in order (D-071: models with the same list share a loadout).
std::vector<std::string> ranged_weapon_names(const core::Model& m) {
    std::vector<std::string> out;
    for (const core::Weapon& w : m.weapons) {
        const bool ranged = std::any_of(w.profiles.begin(), w.profiles.end(),
                                        [](const core::WeaponProfile& p) { return p.kind == core::WeaponKind::Ranged; });
        if (ranged) out.push_back(w.name);
    }
    return out;
}

}  // namespace

ShotPlan::ShotPlan(const core::GameState& base, core::UnitId unit, core::ShootingType type,
                   std::vector<core::FiringDeckWeapon> firing_deck)
    : firing_deck_(std::move(firing_deck)), unit_(unit), type_(type) {
    // M111 (D-113): 24.14 step 3: planned against the state with the embarked models' weapons on the TRANSPORT model.
    const core::GameState with =
        firing_deck_.empty() ? core::GameState{} : core::with_firing_deck(base, core::action::Shoot{unit, type, {}, firing_deck_});
    const core::GameState& state = firing_deck_.empty() ? base : with;
    const core::Unit& u = *state.find_unit(unit);
    for (const core::Model& m : u.models) {
        models_.push_back(m.id);
        // 24.07: outside close-quarters shooting, a non-MONSTER/VEHICLE model fires either its [CLOSE-QUARTERS]
        // weapons or its other ranged weapons.
        if (type != core::ShootingType::CloseQuarters && !core::is_monster_or_vehicle(u, m)) {
            one_set_models_.push_back(m.id);
        }
        if (!u.models.empty() && ranged_weapon_names(m) != ranged_weapon_names(u.models.front())) mixed_ = true;
    }
    // M169 (D-176): a rule's shooting (Guns Blazing, decision::RuleShoot) makes every attack at the rule's one target
    // (D-175), so the plan offers only that unit.
    std::optional<core::UnitId> only;
    if (base.pending) {
        // M203 (D-233, ST3): one at any target names its own unit (no restriction).
        if (const auto* r = std::get_if<core::decision::RuleShoot>(&base.pending->kind);
            r != nullptr && r->unit == unit && r->target != unit) {
            only = r->target;
        }
    }
    for (const core::ShotDeclaration& d : core::shot_options(state, u, type)) {
        if (only && d.target != *only) continue;
        const core::Model& m = *std::find_if(u.models.begin(), u.models.end(),
                                             [&](const core::Model& x) { return x.id == d.model; });
        const core::Weapon& w = m.weapons[d.weapon_index];
        const core::WeaponProfile& p = w.profiles[d.profile_index];
        // The abilities in play: a rule can grant or remove one (D-148).
        const core::WeaponAbilities in_play = core::weapon_abilities(state, u, m, p);
        options_.push_back(ShotOption{d, w.name, p.name, in_play.has<core::ability::Hazardous>(),
                                      p.has<core::ability::Hazardous>(), in_play.has<core::ability::CloseQuarters>(),
                                      in_play.has<core::ability::OneShot>()});
    }
    pick_default();
}

void ShotPlan::pick_default() {
    default_.reset();
    if (!options_.empty()) {
        // The first option; D-071: if it is held ([HAZARDOUS]), the same weapon's first other profile at the same
        // target, else the first option that isn't held (none: no default).
        const ShotOption& first = options_.front();
        const ShotOption* pick = held(first) ? nullptr : &first;
        for (const ShotOption& o : options_) {
            if (pick != nullptr) break;
            if (!held(o) && o.declaration.model == first.declaration.model &&
                o.declaration.weapon_index == first.declaration.weapon_index &&
                o.declaration.target == first.declaration.target) {
                pick = &o;
            }
        }
        for (const ShotOption& o : options_) {
            if (pick != nullptr) break;
            if (!held(o)) pick = &o;
        }
        if (pick != nullptr) default_ = ShotChoice{pick->weapon, pick->declaration.profile_index, pick->declaration.target};
    }
    own_weapons_ = mixed_ && default_.has_value();
}

void ShotPlan::set_firing_deck(const core::GameState& state, std::vector<core::FiringDeckWeapon> firing_deck) {
    ShotPlan next(state, unit_, type_, std::move(firing_deck));
    if (default_) next.default_ = default_;
    next.own_weapons_ = own_weapons_ && next.default_.has_value();
    next.every_weapon_ = every_weapon_;
    // The player's edits stay: the models' own weapons', and those of the weapons lent before and still lent, which can
    // stand at another place after the TRANSPORT model's own (24.14). A weapon newly lent starts from the default.
    const core::Unit* u = state.find_unit(unit_);
    for (const auto& [model, edited] : overrides_) {
        const core::Model* m = u != nullptr ? core::find_model(*u, model) : nullptr;
        if (m == nullptr) continue;
        const std::size_t own = m->weapons.size();
        const std::vector<core::ShotDeclaration> now = next.declarations_for(model);
        std::vector<core::ShotDeclaration> kept = edited;
        std::erase_if(kept, [&](const core::ShotDeclaration& d) { return d.weapon_index >= own; });
        next.overrides_[model] = std::move(kept);
        if (model != u->models.front().id) continue;  // with_firing_deck lends them to the first model
        for (std::size_t k = 0; k < next.firing_deck_.size(); ++k) {
            const auto before = std::find(firing_deck_.begin(), firing_deck_.end(), next.firing_deck_[k]);
            const bool kept_lent = before != firing_deck_.end();
            const std::size_t was = own + static_cast<std::size_t>(before - firing_deck_.begin());
            const std::vector<core::ShotDeclaration>& from = kept_lent ? edited : now;
            const std::size_t index = kept_lent ? was : own + k;
            const auto shot = std::find_if(from.begin(), from.end(),
                                           [&](const core::ShotDeclaration& d) { return d.weapon_index == index; });
            if (shot == from.end()) continue;  // it holds fire
            core::ShotDeclaration d = *shot;
            d.weapon_index = own + k;
            next.set_weapon(model, d.weapon_index, d);
        }
    }
    *this = std::move(next);
}

std::vector<ShotOption> ShotPlan::options_for(core::ModelId model) const {
    std::vector<ShotOption> out;
    for (const ShotOption& o : options_) {
        if (o.declaration.model == model) out.push_back(o);
    }
    return out;
}

std::vector<ShotChoice> ShotPlan::choices() const {
    std::vector<ShotChoice> out;
    for (const ShotOption& o : options_) {
        const ShotChoice c{o.weapon, o.declaration.profile_index, o.declaration.target};
        if (std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
    }
    return out;
}

void ShotPlan::override_model(core::ModelId model, std::optional<core::ShotDeclaration> choice) {
    overrides_[model] = choice ? std::vector<core::ShotDeclaration>{*choice} : std::vector<core::ShotDeclaration>{};
}

bool ShotPlan::one_set(core::ModelId model) const {
    return std::find(one_set_models_.begin(), one_set_models_.end(), model) != one_set_models_.end();
}

void ShotPlan::set_weapon(core::ModelId model, std::size_t weapon_index, std::optional<core::ShotDeclaration> choice) {
    const auto close = [&](const core::ShotDeclaration& d) {
        return std::any_of(options_.begin(), options_.end(),
                           [&](const ShotOption& o) { return o.declaration == d && o.close_quarters; });
    };
    std::vector<core::ShotDeclaration> all = declarations_for(model);
    std::erase_if(all, [&](const core::ShotDeclaration& d) {
        if (d.weapon_index == weapon_index) return true;
        return choice && one_set(model) && close(d) != close(*choice);  // 24.07: one set only
    });
    if (choice) {
        const auto at = std::find_if(all.begin(), all.end(),
                                     [&](const core::ShotDeclaration& d) { return d.weapon_index > weapon_index; });
        all.insert(at, *choice);
    }
    overrides_[model] = std::move(all);
}

std::vector<core::ShotDeclaration> ShotPlan::own_weapons(core::ModelId model, core::UnitId target,
                                                         std::optional<bool> close_quarters) const {
    std::vector<const ShotOption*> mine;
    for (const ShotOption& o : options_) {
        if (one_target() && o.declaration.target != target) continue;  // 15.09: the others hold fire
        if (o.declaration.model == model && !held(o)) mine.push_back(&o);
    }
    if (mine.empty()) return {};
    // The model's target: the unit default's if any of its weapons reaches it, else the first it can reach.
    core::UnitId at = mine.front()->declaration.target;
    for (const ShotOption* o : mine) {
        if (o->declaration.target == target) at = target;
    }
    // One option per weapon, in weapon order (options are listed in that order): its first profile at the model's
    // target if it reaches it, else at its first target.
    std::vector<const ShotOption*> picks;
    for (const ShotOption* o : mine) {
        const std::size_t w = o->declaration.weapon_index;
        if (std::any_of(picks.begin(), picks.end(), [w](const ShotOption* p) { return p->declaration.weapon_index == w; })) {
            continue;
        }
        const ShotOption* pick = o;
        for (const ShotOption* x : mine) {
            if (x->declaration.weapon_index == w && x->declaration.target == at) {
                pick = x;
                break;
            }
        }
        picks.push_back(pick);
    }
    // 24.07: one set only. The set with more weapons reaching the model's target; a tie, its other ranged weapons.
    const bool only_one = one_set(model);
    bool use_cq = close_quarters.value_or(false);
    if (only_one && !close_quarters) {
        int cq = 0;
        int other = 0;
        bool any_other = false;
        for (const ShotOption* p : picks) {
            any_other = any_other || !p->close_quarters;
            if (p->declaration.target == at) (p->close_quarters ? cq : other) += 1;
        }
        use_cq = !any_other || cq > other;
    }
    std::vector<core::ShotDeclaration> out;
    for (const ShotOption* p : picks) {
        if (!only_one || p->close_quarters == use_cq) out.push_back(p->declaration);
    }
    return out;
}

std::vector<core::ShotDeclaration> ShotPlan::declarations_for(core::ModelId model) const {
    if (const auto it = overrides_.find(model); it != overrides_.end()) {
        return it->second;
    }
    if (!default_) return {};
    if (own_weapons_) return own_weapons(model, default_->target);  // D-071: a mixed loadout's default
    // The choice on each of the model's weapons of that name (a model can carry two).
    std::vector<core::ShotDeclaration> chosen;
    bool close_quarters = false;
    for (const ShotOption& o : options_) {
        if (o.declaration.model == model && o.weapon == default_->weapon &&
            o.declaration.profile_index == default_->profile_index && o.declaration.target == default_->target) {
            if (!every_weapon_) return {o.declaration};
            chosen.push_back(o.declaration);
            close_quarters = o.close_quarters;
        }
    }
    if (!chosen.empty()) {
        // D-190 part 29: with it, the model's other weapons (of the same set, 24.07), in weapon order.
        for (const core::ShotDeclaration& d : own_weapons(model, default_->target, close_quarters)) {
            const bool there = std::any_of(chosen.begin(), chosen.end(), [&](const core::ShotDeclaration& c) {
                return c.weapon_index == d.weapon_index;
            });
            if (!there) chosen.push_back(d);
        }
        std::sort(chosen.begin(), chosen.end(), [](const core::ShotDeclaration& x, const core::ShotDeclaration& y) {
            return x.weapon_index < y.weapon_index;
        });
        return chosen;
    }
    if (mixed_ || every_weapon_) return own_weapons(model, default_->target);  // D-071: a model without the chosen weapon
    return {};  // e.g. out of range: this model doesn't fire
}

std::optional<core::ShotDeclaration> ShotPlan::declaration_for(core::ModelId model) const {
    const std::vector<core::ShotDeclaration> all = declarations_for(model);
    if (all.empty()) return std::nullopt;
    return all.front();
}

core::action::Shoot ShotPlan::expand() const {
    core::action::Shoot a{unit_, type_, {}, firing_deck_};
    for (const core::ModelId m : models_) {
        for (const core::ShotDeclaration& d : declarations_for(m)) a.shots.push_back(d);
    }
    return a;
}

core::action::Shoot ShotPlan::every_weapon_at(core::UnitId target) const {
    core::action::Shoot a{unit_, type_, {}, firing_deck_};
    for (const core::ModelId m : models_) {
        for (const core::ShotDeclaration& d : own_weapons(m, target)) a.shots.push_back(d);
    }
    return a;
}

std::string firing_deck_label(const core::GameState& state, const core::FiringDeckWeapon& option) {
    for (const core::EmbarkedUnit& e : state.embarked) {
        for (const core::Model& m : e.unit.models) {
            if (m.id != option.model || option.weapon_index >= m.weapons.size()) continue;
            return m.weapons[option.weapon_index].name + " (model " + std::to_string(m.id.v) + ", " +
                   unit_display_name(state, e.unit.id) + ")";
        }
    }
    return "model " + std::to_string(option.model.v) + "'s weapon " + std::to_string(option.weapon_index);
}

std::vector<core::FiringDeckWeapon> toggle_firing_deck(std::vector<core::FiringDeckWeapon> selected,
                                                       const core::FiringDeckWeapon& option, int x) {
    const auto same = std::find(selected.begin(), selected.end(), option);
    if (same != selected.end()) {
        selected.erase(same);
        return selected;
    }
    // One ranged weapon per model (24.14 step 2): another of the same model's is replaced.
    std::erase_if(selected, [&](const core::FiringDeckWeapon& f) { return f.model == option.model; });
    if (static_cast<int>(selected.size()) < x) selected.push_back(option);
    return selected;
}

std::vector<core::FiringDeckWeapon> toggle_firing_deck(const core::GameState& state, core::UnitId transport,
                                                       std::vector<core::FiringDeckWeapon> selected,
                                                       const core::FiringDeckWeapon& option, int x) {
    const core::Unit* t = state.find_unit(transport);
    std::vector<core::FiringDeckWeapon> after = toggle_firing_deck(selected, option, x);
    if (t == nullptr || std::find(after.begin(), after.end(), option) == after.end()) return after;
    int counted = 0;
    for (const core::FiringDeckWeapon& f : after) counted += core::firing_deck_weight(state, *t, f.model);
    if (counted > x) std::erase(after, option);  // no room for it
    return after;
}

}  // namespace wh40k::client
