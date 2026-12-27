#include "firing_plan.hpp"

#include <algorithm>
#include <limits>
#include <span>
#include <utility>

#include "core/geometry/distance.hpp"
#include "core/geometry/terrain_shape.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"
#include "dice_cards.hpp"
#include "event_text.hpp"
#include "rules_help.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

// A weapon's name with its profile: the profile's own when it starts with the weapon's ("Plasma gun - standard").
std::string weapon_title(const std::string& weapon, const std::string& profile) {
    if (profile.empty() || profile.starts_with(weapon)) return profile.empty() ? weapon : profile;
    return weapon + " (" + profile + ")";
}

struct Why {
    std::string words;
    std::string reason;
};

// Why `weapon` of `m` can't fire at `target`.
Why why_not(const core::GameState& state, const core::Unit& shooter, const core::Model& m, std::size_t weapon,
            core::ShootingType type, const core::Unit& target) {
    const std::string name = unit_player_name(state, target.id);
    std::string reason;
    for (std::size_t p = 0; weapon < m.weapons.size() && p < m.weapons[weapon].profiles.size(); ++p) {
        if (m.weapons[weapon].profiles[p].kind != core::WeaponKind::Ranged) continue;
        const core::ShotDeclaration d{m.id, weapon, p, target.id};
        const std::vector<std::string> problems =
            core::shot_problems(state, shooter, type, std::span<const core::ShotDeclaration>(&d, 1));
        if (!problems.empty() && reason.empty()) reason = plain_text(problems.front());
    }
    const core::VisibilityProblem seen = core::visibility_problem(state, m, target);
    // 10.07: an [INDIRECT FIRE] weapon in indirect shooting needs no line of sight: the engine's reason is another one.
    const bool sight = type != core::ShootingType::Indirect || reason == plain_text(seen.text);
    switch (seen.kind) {
        case core::VisibilityProblemKind::Terrain:
        case core::VisibilityProblemKind::Models:
            if (sight) return {"can't see " + name, plain_text(seen.text)};
            break;
        case core::VisibilityProblemKind::Hidden:
            if (sight) return {name + " is hidden from it", plain_text(seen.text)};
            break;
        case core::VisibilityProblemKind::LoneOperative: return {"too far from " + name, plain_text(seen.text)};
        case core::VisibilityProblemKind::None: break;
    }
    const bool range = reason.find("is not within range") != std::string::npos;
    return {(range ? "out of range of " : "can't fire at ") + name, reason};
}

// Its row for one weapon of one model.
FiringRow weapon_row(const core::GameState& state, const core::Unit& shooter, const core::Model& m, int number,
                     std::size_t weapon, const ShotPlan& plan, const std::vector<ShotOption>& options,
                     const std::vector<core::ShotDeclaration>& firing, const core::Unit* aimed) {
    FiringRow row;
    row.numbers = {number};
    row.weapons = {FiringWeapon{m.id, weapon}};
    std::optional<core::ShotDeclaration> now;
    for (const core::ShotDeclaration& d : firing) {
        if (d.weapon_index == weapon) now = d;
    }
    // The profile shown: the one that fires, else the first it can, else the weapon's first ranged one.
    std::optional<std::size_t> profile;
    std::vector<std::size_t> profiles;
    bool only_hazardous = true;
    bool only_one_shot = true;
    bool reaches_aimed = false;
    bool reaches_safely = false;  // ... with a profile that isn't [HAZARDOUS]
    for (const ShotOption& o : options) {
        if (o.declaration.weapon_index != weapon) continue;
        if (row.name.empty()) row.name = o.weapon;
        if (!profile) profile = o.declaration.profile_index;
        if (std::find(profiles.begin(), profiles.end(), o.declaration.profile_index) == profiles.end()) {
            profiles.push_back(o.declaration.profile_index);
        }
        only_hazardous = only_hazardous && o.hazardous;
        only_one_shot = only_one_shot && o.one_shot;
        const bool there = aimed != nullptr && o.declaration.target == aimed->id;
        reaches_aimed = reaches_aimed || there;
        reaches_safely = reaches_safely || (there && !o.hazardous);
    }
    if (now) profile = now->profile_index;
    for (const ShotOption& o : options) {
        if (o.declaration.weapon_index != weapon) continue;
        std::string label = unit_player_name(state, o.declaration.target);
        if (profiles.size() > 1) label += " \u00b7 " + weapon_title(o.weapon, o.profile);
        row.options.push_back(FiringOption{label, o.declaration.target, {o.declaration}, now == o.declaration});
        if (o.declaration.profile_index == profile) row.name = weapon_title(o.weapon, o.profile);
    }
    if (weapon < m.weapons.size()) {
        const core::Weapon& w = m.weapons[weapon];
        for (std::size_t p = 0; p < w.profiles.size() && !profile; ++p) {
            if (w.profiles[p].kind == core::WeaponKind::Ranged) profile = p;
        }
        if (profile && *profile < w.profiles.size()) {
            row.name = weapon_title(w.name, w.profiles[*profile].name);
            row.stats = profile_stats(w.profiles[*profile]);
        }
    }
    if (now) row.target = now->target;
    row.elsewhere = now && aimed != nullptr && now->target != aimed->id;
    // A held weapon the player sent elsewhere is their choice; one that fires there unasked couldn't reach the aimed unit.
    const bool held_now = std::any_of(options.begin(), options.end(), [&](const ShotOption& o) {
        return now == o.declaration && (o.hazardous || o.one_shot);
    });
    row.switched = row.elsewhere && !reaches_safely && !held_now;
    if (aimed != nullptr && !reaches_aimed) {
        const Why why = why_not(state, shooter, m, weapon, plan.type(), *aimed);
        row.why = why.words;
        row.reason = why.reason;
    } else if (row.switched) {
        row.why = "can reach " + unit_player_name(state, aimed->id) + " only with a hazardous profile";
    } else if (!now && !firing.empty() && plan.one_set(m.id)) {
        const bool close = std::any_of(options.begin(), options.end(), [&](const ShotOption& o) {
            return o.declaration.weapon_index == weapon && o.close_quarters;
        });
        const bool other = std::any_of(options.begin(), options.end(), [&](const ShotOption& o) {
            return o.close_quarters != close &&
                   std::find(firing.begin(), firing.end(), o.declaration) != firing.end();
        });
        if (other) {
            row.why = "not with its other weapons";
            row.reason = "A model fires its pistols and close-quarters weapons, or its other ranged weapons (24.07).";
        }
    }
    if (!now && row.why.empty() && only_hazardous) row.why = "hazardous: fires only if you pick it";
    if (!now && row.why.empty() && only_one_shot) row.why = "one shot a battle: fires only if you pick it";
    return row;
}

// Two rows of the whole unit's view are one when their weapons fire alike.
bool alike(const FiringRow& a, const FiringRow& b) {
    return a.name == b.name && a.stats == b.stats && a.target == b.target && a.why == b.why && a.switched == b.switched &&
           a.options.empty() == b.options.empty();
}

void merge(FiringRow& into, const FiringRow& row) {
    for (const int n : row.numbers) {
        if (into.numbers.empty() || into.numbers.back() != n) into.numbers.push_back(n);
    }
    into.weapons.insert(into.weapons.end(), row.weapons.begin(), row.weapons.end());
    for (const FiringOption& o : row.options) {
        const auto same = std::find_if(into.options.begin(), into.options.end(), [&](const FiringOption& x) {
            return x.target == o.target && x.label == o.label;
        });
        if (same == into.options.end()) {
            into.options.push_back(o);
        } else {
            same->shots.insert(same->shots.end(), o.shots.begin(), o.shots.end());
        }
    }
}

std::string count_of(std::size_t n, const std::string& one, const std::string& many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

void write_note(const core::GameState& state, const std::vector<FiringRow>& rows, FiringPlanView& view) {
    const auto many = std::count_if(rows.begin(), rows.end(), [](const FiringRow& r) { return r.switched; });
    if (many == 0) return;
    const auto first = std::find_if(rows.begin(), rows.end(), [](const FiringRow& r) { return r.switched; });
    const auto n = static_cast<std::size_t>(many);
    view.note_title = count_of(n, "weapon fires", "weapons fire") + " at a different target.";
    // One reason and one target for them all, or each row says its own.
    const bool same = std::all_of(rows.begin(), rows.end(), [&](const FiringRow& r) {
        return !r.switched || (r.why == first->why && r.target == first->target);
    });
    if (same) {
        std::string who = n == 1 ? first->name + " " + std::to_string(first->numbers.front()) : std::string("They");
        std::string why = first->why;
        const bool hidden = why.ends_with(" is hidden from it");
        const bool range = why.starts_with("out of range") || why.starts_with("too far");
        if (hidden) {
            view.note = why + ", so " + (n == 1 ? "it fires" : "they fire");
        } else {
            if (range) why = (n == 1 ? "is " : "are ") + why;
            view.note = who + " " + why + ", so " + (n == 1 ? "it fires" : "they fire");
        }
        view.note += " at " + unit_player_name(state, *first->target) + ". ";
    }
    view.note += n == 1 ? "Change it, or set it to Hold fire." : "Change them, or set them to Hold fire.";
}

FiringPlanView plan_view(const core::GameState& state, const ShotPlan& plan, bool whole_unit) {
    FiringPlanView view;
    const core::Unit* shooter = state.find_unit(plan.unit());
    if (shooter == nullptr) return view;
    if (plan.unit_default()) view.aimed = plan.unit_default()->target;
    const core::Unit* aimed = view.aimed ? state.find_unit(*view.aimed) : nullptr;
    std::vector<FiringRow> rows;
    int number = 0;
    for (const core::Model& m : shooter->models) {
        ++number;
        std::vector<ShotOption> options = plan.options_for(m.id);
        if (plan.one_target() && view.aimed) {  // 15.09: another unit is picked on the board, for them all
            std::erase_if(options, [&](const ShotOption& o) { return o.declaration.target != *view.aimed; });
        }
        const std::vector<core::ShotDeclaration> firing = plan.declarations_for(m.id);
        std::vector<std::size_t> weapons;
        for (std::size_t w = 0; w < m.weapons.size(); ++w) {
            const auto& ps = m.weapons[w].profiles;
            if (std::any_of(ps.begin(), ps.end(),
                            [](const core::WeaponProfile& p) { return p.kind == core::WeaponKind::Ranged; })) {
                weapons.push_back(w);
            }
        }
        for (const ShotOption& o : options) {  // 24.14: the embarked models' weapons, after its own
            const std::size_t w = o.declaration.weapon_index;
            if (std::find(weapons.begin(), weapons.end(), w) == weapons.end()) weapons.push_back(w);
        }
        for (const std::size_t w : weapons) {
            rows.push_back(weapon_row(state, *shooter, m, number, w, plan, options, firing, aimed));
        }
    }
    write_note(state, rows, view);
    // What goes at each target, by weapon.
    std::vector<std::pair<core::UnitId, std::vector<std::pair<std::string, int>>>> at;
    for (const FiringRow& r : rows) {
        if (!r.target) continue;
        auto t = std::find_if(at.begin(), at.end(), [&](const auto& x) { return x.first == *r.target; });
        if (t == at.end()) t = at.insert(at.end(), {*r.target, {}});
        auto w = std::find_if(t->second.begin(), t->second.end(), [&](const auto& x) { return x.first == r.name; });
        if (w == t->second.end()) w = t->second.insert(t->second.end(), {r.name, 0});
        ++w->second;
    }
    std::stable_partition(at.begin(), at.end(), [&](const auto& x) { return x.first == view.aimed; });
    for (const auto& [unit, weapons] : at) {
        FiringTarget t{unit, unit == view.aimed, {}};
        for (const auto& [name, n] : weapons) t.what += (t.what.empty() ? "" : ", ") + std::to_string(n) + " " + name;
        view.targets.push_back(std::move(t));
    }
    if (!whole_unit) {
        view.rows = std::move(rows);
        return view;
    }
    for (const FiringRow& r : rows) {
        const auto same = std::find_if(view.rows.begin(), view.rows.end(), [&](const FiringRow& x) { return alike(x, r); });
        if (same == view.rows.end()) {
            view.rows.push_back(r);
        } else {
            merge(*same, r);
        }
    }
    for (FiringRow& r : view.rows) {
        for (FiringOption& o : r.options) {
            if (r.weapons.size() > 1 && o.shots.size() < r.weapons.size()) {
                o.label += " (" + std::to_string(o.shots.size()) + " of " + std::to_string(r.weapons.size()) + ")";
            }
        }
    }
    return view;
}

}  // namespace

FiringPlanView firing_plan_view(const core::GameState& state, const ShotPlan& plan, bool whole_unit) {
    if (!plan.firing_deck().empty()) {  // 24.14: on the state where the TRANSPORT model has the lent weapons
        const core::GameState lent = core::with_firing_deck(state, plan.expand());
        return plan_view(lent, plan, whole_unit);
    }
    return plan_view(state, plan, whole_unit);
}

void set_firing_row(ShotPlan& plan, const FiringRow& row, const std::optional<FiringOption>& option) {
    if (!option) {
        for (const FiringWeapon& w : row.weapons) plan.set_weapon(w.model, w.weapon_index, std::nullopt);
        return;
    }
    for (const core::ShotDeclaration& d : option->shots) plan.set_weapon(d.model, d.weapon_index, d);
}

std::size_t first_firing_row(const FiringPlanView& view) {
    std::optional<std::size_t> fires;
    for (std::size_t i = 0; i < view.rows.size(); ++i) {
        if (view.rows[i].switched) return i;
        if (!fires && view.rows[i].target) fires = i;
    }
    return fires.value_or(0);
}

std::size_t firing_row_of(const FiringPlanView& view, const FiringWeapon& weapon) {
    for (std::size_t i = 0; i < view.rows.size(); ++i) {
        const std::vector<FiringWeapon>& in = view.rows[i].weapons;
        if (std::find(in.begin(), in.end(), weapon) != in.end()) return i;
    }
    return 0;
}

std::size_t next_firing_row(const FiringPlanView& view, std::size_t row) {
    for (std::size_t step = 1; step <= view.rows.size(); ++step) {
        const std::size_t i = (row + step) % view.rows.size();
        if (!view.rows[i].options.empty()) return i;
    }
    return row;
}

std::optional<core::SightLine> blocked_sight(const core::GameState& state, core::ModelId model, core::UnitId target) {
    const core::Model* from = core::find_model(state, model);
    const core::Unit* unit = state.find_unit(target);
    if (from == nullptr || unit == nullptr || unit->models.empty()) return std::nullopt;
    if (core::visibility_problem(state, *from, *unit).kind != core::VisibilityProblemKind::Terrain) return std::nullopt;
    const core::Model* to = &unit->models.front();
    for (const core::Model& m : unit->models) {
        if (core::centre_distance(from->position, m.position) < core::centre_distance(from->position, to->position)) to = &m;
    }
    core::TerrainView view(state);
    const auto blockers = view.sight_blockers(view.within_mask(*from) | view.within_mask(*to));
    const auto point = [&](double t) {
        return core::oval_detail::Vec{from->position.x + t * (to->position.x - from->position.x),
                                      from->position.y + t * (to->position.y - from->position.y)};
    };
    const auto meets = [&](double t) {
        return std::any_of(blockers.begin(), blockers.end(), [&](const core::TerrainShape* s) {
            return core::segment_shape_distance(point(0.0), point(t), *s) <= 0.0;
        });
    };
    if (!meets(1.0)) return std::nullopt;  // blocked for every line between the bases but the centres'
    double clear = 0.0;
    double blocked = 1.0;
    for (int i = 0; i < 24; ++i) {
        const double mid = 0.5 * (clear + blocked);
        (meets(mid) ? blocked : clear) = mid;
    }
    const core::oval_detail::Vec p = point(blocked);
    return core::SightLine{from->position, core::Position{static_cast<float>(p.x), static_cast<float>(p.y)}};
}

}  // namespace wh40k::client
