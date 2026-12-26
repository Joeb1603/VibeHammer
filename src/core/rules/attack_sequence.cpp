#include "core/rules/attack_sequence.hpp"

#include "core/model/attached.hpp"

#include "core/rules/core_abilities.hpp"

#include <algorithm>
#include <set>
#include <numeric>
#include <stdexcept>
#include <string>
#include <variant>

#include "core/dice/modifiers.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/state/queries.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/state/game_state.hpp"

namespace wh40k::core {

namespace {

// Abilities whose effects (anything unrecognised) are not implemented yet. Validation refuses them when they are
// selected (D-026, D-071); this second safety net refuses to resolve them wrongly.
// [TWIN-LINKED] is implemented since M61 (D-072), [DEVASTATING WOUNDS] since M99 (D-101).
void reject_unimplemented(const AttackProfile& profile) {
    for (const WeaponAbility& a : profile.attack_time_abilities) {
        if (const auto* u = std::get_if<ability::Unknown>(&a)) {
            throw std::logic_error("D-071: the ability '" + u->text + "' is not implemented");
        }
    }
}

bool contains(std::span<const ModelId> ids, ModelId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

}  // namespace

// ---- 05.01 ----

int HitRolls::rolled_hits() const {
    return static_cast<int>(std::count_if(rolls.begin(), rolls.end(), [](const HitRoll& r) {
        return r.outcome != HitOutcome::Fail;
    }));
}

int HitRolls::hits() const { return rolled_hits() + sustained_hits; }

int HitRolls::critical_hits() const {
    return static_cast<int>(std::count_if(rolls.begin(), rolls.end(), [](const HitRoll& r) {
        return r.outcome == HitOutcome::CriticalHit;
    }));
}

std::vector<int> roll_hit_faces(DiceSource& dice, const AttackProfile& profile, int attack_dice) {
    if (profile.torrent) return {};  // 24.37: automatically hits; no hit roll is made
    return roll_d6s(dice, attack_dice);
}

HitRolls judge_hit_rolls(const AttackProfile& profile, int attack_dice, std::span<const int> faces) {
    HitRolls out;
    const int modifier = cap_hit_wound_modifier(profile.hit_modifier);  // D-011
    const int sustained = sustained_hits(profile);                      // 24.36 [SUSTAINED HITS X]
    if (profile.torrent) {
        for (int i = 0; i < attack_dice; ++i) {
            HitRoll r;
            r.outcome = HitOutcome::AutoHit;  // 24.37: automatically hits; no hit roll
            out.rolls.push_back(r);
        }
        return out;
    }
    for (const int u : faces) {
        HitRoll r;
        const int m = modified_result(u, modifier);
        r.unmodified = u;
        r.modified = m;
        if (profile.snap_shooting) {
            // 15.09 (D-097): "only hits on an unmodified hit roll of 6 (irrespective of the attacking weapon's BS
            // characteristic or any modifiers). Those hits are not critical hits" (the app's text, the user's ruling).
            // M161 (D-167, S2): a record's X+ instead.
            const bool hits = u == 6 || (profile.snap_hits_on && u >= *profile.snap_hits_on);
            r.outcome = hits ? HitOutcome::Hit : HitOutcome::Fail;
        } else if (u <= profile.unmodified_hit_fails_to) {
            // an unmodified 1 (05.01); 10.07 (D-103): 1-5, or 1-3, for an [INDIRECT FIRE] weapon in indirect shooting
            r.outcome = HitOutcome::Fail;
        } else if (u >= profile.critical_hit_on || (u >= profile.critical_hit_on_success && m >= profile.skill.value())) {
            r.outcome = HitOutcome::CriticalHit;  // unmodified 6 (M146, D-148: or a record's X+)
            out.sustained_hits += sustained;      // 24.36: X additional hits on the target
        } else if (m >= profile.skill.value()) {
            r.outcome = HitOutcome::Hit;
        } else {
            r.outcome = HitOutcome::Fail;
        }
        out.rolls.push_back(r);
    }
    return out;
}

HitRolls make_hit_rolls(DiceSource& dice, const AttackProfile& profile, int attack_dice) {
    reject_unimplemented(profile);
    const std::vector<int> faces = roll_hit_faces(dice, profile, attack_dice);
    return judge_hit_rolls(profile, attack_dice, faces);
}

// ---- 05.02 ----

int required_wound_roll(int strength, int toughness) {
    if (strength >= 2 * toughness) return 2;  // twice (or more than twice)
    if (strength > toughness) return 3;
    if (strength == toughness) return 4;
    if (2 * strength <= toughness) return 6;  // half (or less than half)
    return 5;                                 // less than
}

namespace {

template <typename T>
int highest_toughness(const Unit& target, T toughness_of) {
    if (target.models.empty()) {
        throw std::logic_error("05.02: target unit '" + target.name + "' has no models");
    }
    // 19.02 / app 05.02.01 (D-109, M107): an attached unit with bodyguard models on the battlefield uses the highest T
    // among them; otherwise the highest T among the unit's models (which also settles a unit of mixed T).
    const bool bodyguards = is_attached(target) && bodyguard_models_left(target) > 0;
    int t = 0;
    for (const Model& m : target.models) {
        if (bodyguards && !is_bodyguard_model(target, m.id)) continue;
        t = std::max(t, toughness_of(m));
    }
    return t;
}

}  // namespace

int target_toughness(const Unit& target) {
    return highest_toughness(target, [&target](const Model& m) { return toughness(target, m); });
}

int target_toughness(const GameState& state, const Unit& target) {
    if (!records_in_play(state)) return target_toughness(target);  // M146 (D-148)
    return highest_toughness(target, [&state, &target](const Model& m) { return toughness(state, target, m); });
}

int WoundRolls::wounds() const {
    return automatic + static_cast<int>(std::count_if(rolls.begin(), rolls.end(), [](const WoundRoll& r) {
        return r.outcome != WoundOutcome::Fail;
    }));
}

int WoundRolls::critical_wounds() const {
    return static_cast<int>(std::count_if(rolls.begin(), rolls.end(), [](const WoundRoll& r) {
        return r.outcome == WoundOutcome::CriticalWound;
    }));
}

WoundRoll wound_roll_result(int unmodified, int modifier, int required, int critical_on, int critical_on_success) {
    WoundRoll r;
    r.unmodified = unmodified;
    r.modified = modified_result(unmodified, modifier);
    if (r.unmodified == 1) {
        r.outcome = WoundOutcome::Fail;
    } else if (r.unmodified >= critical_on || (r.unmodified >= critical_on_success && r.modified >= required)) {
        r.outcome = WoundOutcome::CriticalWound;  // an unmodified 6, or 24.03's Y+ (D-101); D-169: a successful X+
    } else if (r.modified >= required) {
        r.outcome = WoundOutcome::Wound;
    } else {
        r.outcome = WoundOutcome::Fail;
    }
    return r;
}

int automatic_wounds(const AttackProfile& profile, const HitRolls& hits) {
    // 24.23; M102 (D-104): with [DEVASTATING WOUNDS] too the attacker chooses (lethal_choice_needed), so none here.
    return lethal_hits(profile) && !devastating_wounds(profile) ? hits.critical_hits() : 0;
}

bool lethal_choice_needed(const AttackProfile& profile, const HitRolls& hits) {
    return lethal_hits(profile) && devastating_wounds(profile) && hits.critical_hits() > 0;
}

int random_sustained_dice(const AttackProfile& profile, const HitRolls& hits) {
    const std::optional<DiceExpr> x = random_sustained_hits(profile);
    return x ? hits.critical_hits() * x->num_dice : 0;
}

void apply_random_sustained_hits(const AttackProfile& profile, HitRolls& hits, std::span<const int> faces) {
    const std::optional<DiceExpr> x = random_sustained_hits(profile);
    if (!x) throw std::logic_error("D-104: the profile has no random [SUSTAINED HITS] X");
    if (static_cast<int>(faces.size()) != random_sustained_dice(profile, hits)) {
        throw std::logic_error("D-104: the wrong number of dice for the random [SUSTAINED HITS] X");
    }
    hits.sustained_rolls.clear();
    hits.sustained_hits = 0;
    const auto n = static_cast<std::size_t>(x->num_dice);
    for (std::size_t i = 0; i + n <= faces.size() && n > 0; i += n) {
        hits.sustained_rolls.push_back(characteristic_from_faces(*x, faces.subspan(i, n)));
        hits.sustained_hits += hits.sustained_rolls.back().value;  // 24.36: X additional hits on the target
    }
}

WoundRolls judge_wound_rolls(const AttackProfile& profile, int toughness, std::span<const int> faces, int automatic) {
    WoundRolls out;
    out.automatic = automatic;  // 24.23 (D-102)
    out.required = required_wound_roll(profile.strength, toughness);
    const int modifier = cap_hit_wound_modifier(profile.wound_modifier);  // D-011
    for (const int face : faces) {
        out.rolls.push_back(wound_roll_result(face, modifier, out.required, profile.critical_wound_on,
                                            profile.critical_wound_on_success));
    }
    return out;
}

WoundRolls make_wound_rolls(DiceSource& dice, const AttackProfile& profile, int hits, int toughness, int automatic) {
    reject_unimplemented(profile);
    const std::vector<int> faces = roll_d6s(dice, hits - automatic);  // 24.23: no wound roll for an automatic wound
    return judge_wound_rolls(profile, toughness, faces, automatic);
}

// ---- 24.38 [TWIN-LINKED] ----

bool twin_linked(const AttackProfile& profile) {
    return std::any_of(profile.attack_time_abilities.begin(), profile.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<ability::TwinLinked>(a); });
}

std::vector<std::size_t> failed_wound_rolls(const WoundRolls& rolls) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < rolls.rolls.size(); ++i) {
        if (rolls.rolls[i].outcome == WoundOutcome::Fail) out.push_back(i);
    }
    return out;
}

std::vector<WoundReroll> reroll_wound_rolls(DiceSource& dice, const AttackProfile& profile, WoundRolls& rolls,
                                            std::span<const std::size_t> indices) {
    std::vector<std::size_t> order(indices.begin(), indices.end());
    std::sort(order.begin(), order.end());
    if (std::adjacent_find(order.begin(), order.end()) != order.end()) {
        throw std::logic_error("D-011: a wound roll can't be re-rolled more than once");
    }
    if (!order.empty() && order.back() >= rolls.rolls.size()) {
        throw std::logic_error("24.38: wound roll " + std::to_string(order.back()) + " does not exist");
    }
    const int modifier = cap_hit_wound_modifier(profile.wound_modifier);  // D-011: after the re-roll
    std::vector<WoundReroll> out;
    for (const std::size_t i : order) {
        WoundReroll r;
        r.index = i;
        r.before = rolls.rolls[i];
        // the new roll replaces the old one
        r.after = wound_roll_result(dice.roll_d6(), modifier, rolls.required, profile.critical_wound_on,
                                    profile.critical_wound_on_success);
        rolls.rolls[i] = r.after;
        out.push_back(r);
    }
    return out;
}

// ---- 05.03 ----

namespace {

template <typename Sv, typename InSv>
std::vector<AllocationGroup> allocation_groups(const Unit& target, Sv save_of, InSv invuln_of) {
    std::vector<AllocationGroup> groups;
    for (const Model& m : target.models) {
        // M145 (D-147): the group's W, Sv and InSv are the models' characteristics in play.
        const int w = wounds_characteristic(target, m);
        const std::optional<int> sv = save_of(m);
        const std::optional<int> insv = invuln_of(m);
        if (is_character(target, m)) {
            groups.push_back(AllocationGroup{{m.id}, true, w, sv, insv});
            continue;
        }
        auto it = std::find_if(groups.begin(), groups.end(), [&](const AllocationGroup& g) {
            return !g.character && g.wounds == w && g.save == sv && g.invuln_save == insv;
        });
        if (it == groups.end()) {
            groups.push_back(AllocationGroup{{m.id}, false, w, sv, insv});
        } else {
            it->models.push_back(m.id);
        }
    }
    return groups;
}

}  // namespace

std::vector<AllocationGroup> create_allocation_groups(const Unit& target) {
    return allocation_groups(
        target, [&target](const Model& m) { return save_characteristic(target, m); },
        [&target](const Model& m) { return invuln_save_characteristic(target, m); });
}

std::vector<AllocationGroup> create_allocation_groups(const GameState& state, const Unit& target) {
    if (!records_in_play(state)) return create_allocation_groups(target);  // M146 (D-148)
    return allocation_groups(
        target, [&state, &target](const Model& m) { return save_characteristic(state, target, m); },
        [&state, &target](const Model& m) { return invuln_save_characteristic(state, target, m); });
}

std::vector<AllocationGroup> create_allocation_groups(const GameState& state, const Unit& target, WeaponKind attack) {
    return create_allocation_groups(state, target, SaveAgainst{attack, false, {}, {}});
}

std::vector<AllocationGroup> create_allocation_groups(const GameState& state, const Unit& target,
                                                      const SaveAgainst& attack) {
    if (!records_in_play(state)) return create_allocation_groups(target);
    return allocation_groups(
        target, [&](const Model& m) { return model_save(state, target, m, attack).number(); },
        [&](const Model& m) { return model_invuln_save(state, target, m, attack).number(); });
}

namespace {

bool group_has_wounded_model(const Unit& target, const AllocationGroup& g) {
    for (const ModelId id : g.models) {
        const Model* m = find_model(target, id);
        if (m != nullptr && is_wounded(target, *m)) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::optional<std::string> check_allocation_order(const Unit& target, std::span<const AllocationGroup> groups,
                                                  std::span<const std::size_t> order) {
    // The order must declare every group exactly once.
    std::vector<std::size_t> sorted(order.begin(), order.end());
    std::sort(sorted.begin(), sorted.end());
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        if (sorted[i] != i) {
            return "05.03: the allocation order must list every group exactly once";
        }
    }
    if (sorted.size() != groups.size()) {
        return "05.03: the allocation order must list every group exactly once";
    }

    // A non-CHARACTER group containing a wounded model must be first.
    bool any_wounded_non_character = false;
    for (const AllocationGroup& g : groups) {
        any_wounded_non_character |= !g.character && group_has_wounded_model(target, g);
    }
    if (any_wounded_non_character) {
        const AllocationGroup& first = groups[order.front()];
        if (first.character || !group_has_wounded_model(target, first)) {
            return "05.03: a non-CHARACTER group containing a model that has lost wounds must be first";
        }
    }

    // No CHARACTER group earlier than a non-CHARACTER group; wounded CHARACTER groups before unwounded
    // ones.
    bool seen_character = false;
    bool seen_unwounded_character = false;
    for (const std::size_t gi : order) {
        const AllocationGroup& g = groups[gi];
        if (!g.character) {
            if (seen_character) {
                return "05.03: no CHARACTER group can be earlier than a non-CHARACTER group";
            }
            continue;
        }
        seen_character = true;
        const bool wounded = group_has_wounded_model(target, g);
        if (wounded && seen_unwounded_character) {
            return "05.03: CHARACTER groups with a wounded model must be earlier than those without";
        }
        seen_unwounded_character |= !wounded;
    }
    return std::nullopt;
}

namespace {

// D-273: what 05.03's three bullets need to know of each group, read once.
struct OrderFacts {
    std::vector<bool> character;
    std::vector<bool> wounded;
    bool wounded_non_character = false;
    std::size_t non_characters = 0;
    std::size_t wounded_characters = 0;
};

OrderFacts order_facts(const Unit& target, std::span<const AllocationGroup> groups) {
    OrderFacts f;
    for (const AllocationGroup& g : groups) {
        const bool wounded = group_has_wounded_model(target, g);
        f.character.push_back(g.character);
        f.wounded.push_back(wounded);
        if (g.character) {
            f.wounded_characters += wounded ? 1 : 0;
        } else {
            ++f.non_characters;
            f.wounded_non_character |= wounded;
        }
    }
    return f;
}

// Whether group `g` can come next after `placed` groups, of which `non_characters` non-CHARACTER and
// `wounded_characters` wounded CHARACTER groups: the bullets of 05.03 read on a prefix (check_allocation_order's).
bool can_come_next(const OrderFacts& f, std::size_t g, std::size_t placed, std::size_t non_characters,
                   std::size_t wounded_characters) {
    if (placed == 0 && f.wounded_non_character && (f.character[g] || !f.wounded[g])) return false;
    if (!f.character[g]) return true;
    if (non_characters < f.non_characters) return false;  // no CHARACTER group before a non-CHARACTER one
    return f.wounded[g] || wounded_characters == f.wounded_characters;
}

// Saturating arithmetic for the count.
std::size_t times_capped(std::size_t a, std::size_t b, std::size_t cap) {
    if (a == 0 || b == 0) return 0;
    return a > cap / b ? cap : std::min(cap, a * b);
}

std::size_t factorial_capped(std::size_t n, std::size_t cap) {
    std::size_t out = 1;
    for (std::size_t i = 2; i <= n && out < cap; ++i) out = times_capped(out, i, cap);
    return std::min(out, cap);
}

// Walks the legal orders in lexicographic order, extending `order`; `visit` returns false to stop. Returns false
// once stopped.
template <typename Visit>
bool walk_orders(const OrderFacts& f, std::vector<std::size_t>& order, std::vector<bool>& used,
                 std::size_t non_characters, std::size_t wounded_characters, std::size_t depth, Visit& visit) {
    if (order.size() == depth) return visit(order);
    for (std::size_t g = 0; g < used.size(); ++g) {
        if (used[g] || !can_come_next(f, g, order.size(), non_characters, wounded_characters)) continue;
        used[g] = true;
        order.push_back(g);
        const bool go_on = walk_orders(f, order, used, non_characters + (f.character[g] ? 0 : 1),
                                       wounded_characters + (f.character[g] && f.wounded[g] ? 1 : 0), depth, visit);
        order.pop_back();
        used[g] = false;
        if (!go_on) return false;
    }
    return true;
}

// The first legal completion of a legal prefix: the lowest legal group at each place.
std::vector<std::size_t> first_completion(const OrderFacts& f, std::vector<std::size_t> order) {
    std::vector<bool> used(f.character.size(), false);
    std::size_t non_characters = 0;
    std::size_t wounded_characters = 0;
    for (const std::size_t g : order) {
        used[g] = true;
        non_characters += f.character[g] ? 0 : 1;
        wounded_characters += f.character[g] && f.wounded[g] ? 1 : 0;
    }
    while (order.size() < used.size()) {
        std::size_t g = 0;
        while (used[g] || !can_come_next(f, g, order.size(), non_characters, wounded_characters)) ++g;
        used[g] = true;
        order.push_back(g);
        non_characters += f.character[g] ? 0 : 1;
        wounded_characters += f.character[g] && f.wounded[g] ? 1 : 0;
    }
    return order;
}

}  // namespace

std::size_t legal_allocation_order_count(const Unit& target, std::span<const AllocationGroup> groups,
                                         std::size_t limit) {
    if (limit == 0) return 0;
    const OrderFacts f = order_facts(target, groups);
    std::size_t wounded_non_characters = 0;
    for (std::size_t g = 0; g < groups.size(); ++g) {
        wounded_non_characters += !f.character[g] && f.wounded[g] ? 1 : 0;
    }
    // The non-CHARACTER groups come first (a wounded one first of all), then the wounded CHARACTER groups, then the
    // others: each part in any order.
    const std::size_t non_character_orders =
        f.wounded_non_character
            ? times_capped(wounded_non_characters, factorial_capped(f.non_characters - 1, limit), limit)
            : factorial_capped(f.non_characters, limit);
    const std::size_t characters = groups.size() - f.non_characters;
    return times_capped(times_capped(non_character_orders, factorial_capped(f.wounded_characters, limit), limit),
                        factorial_capped(characters - f.wounded_characters, limit), limit);
}

std::vector<std::size_t> first_legal_allocation_order(const Unit& target, std::span<const AllocationGroup> groups) {
    return first_completion(order_facts(target, groups), {});
}

std::vector<std::vector<std::size_t>> legal_allocation_orders(const Unit& target,
                                                              std::span<const AllocationGroup> groups) {
    const OrderFacts f = order_facts(target, groups);
    std::vector<std::vector<std::size_t>> out;
    std::vector<std::size_t> order;
    std::vector<bool> used(groups.size(), false);
    if (legal_allocation_order_count(target, groups, kMaxListedAllocationOrders + 1) <= kMaxListedAllocationOrders) {
        // Every legal order, in lexicographic order (as the permutations filtered by check_allocation_order were).
        auto all = [&out](const std::vector<std::size_t>& o) {
            out.push_back(o);
            return true;
        };
        walk_orders(f, order, used, 0, 0, groups.size(), all);
        return out;
    }
    // D-273: too many to list: the first completion of every legal prefix, the shorter prefixes first.
    std::set<std::vector<std::size_t>> listed;
    for (std::size_t depth = 1; depth <= groups.size() && out.size() < kMaxListedAllocationOrders; ++depth) {
        auto add = [&](const std::vector<std::size_t>& prefix) {
            std::vector<std::size_t> full = first_completion(f, prefix);
            if (listed.insert(full).second) out.push_back(std::move(full));
            return out.size() < kMaxListedAllocationOrders;
        };
        walk_orders(f, order, used, 0, 0, depth, add);
    }
    return out;
}

std::vector<AllocationGroup> order_groups(std::span<const AllocationGroup> groups,
                                          std::span<const std::size_t> order) {
    std::vector<AllocationGroup> out;
    out.reserve(order.size());
    for (const std::size_t i : order) {
        out.push_back(groups[i]);
    }
    return out;
}

std::vector<int> make_save_rolls(DiceSource& dice, int wounds) {
    std::vector<int> rolls;
    for (int i = 0; i < wounds; ++i) {
        rolls.push_back(dice.roll_d6());
    }
    return rolls;
}

// ---- 05.04 ----

SaveCheck check_save_roll(int unmodified, const AllocationGroup& group, int armour_penetration) {
    SaveCheck c;
    c.unmodified = unmodified;
    c.modified = modified_result(unmodified, armour_penetration);  // D-011: AP uncapped, floor 1
    if (unmodified == 1) {
        c.outcome = SaveOutcome::InflictsDamage;
    } else if (group.invuln_save && unmodified >= *group.invuln_save) {
        c.invulnerable_save = true;  // InSv is not modified by AP
        c.outcome = SaveOutcome::AttackFails;
    } else if (group.save && c.modified >= *group.save) {
        c.outcome = SaveOutcome::AttackFails;
    } else {
        c.outcome = SaveOutcome::InflictsDamage;
    }
    return c;
}

std::optional<std::size_t> current_allocation_group(const Unit& target,
                                                    std::span<const AllocationGroup> ordered) {
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        for (const ModelId id : ordered[i].models) {
            if (find_model(target, id) != nullptr) {
                return i;
            }
        }
    }
    return std::nullopt;
}

std::vector<ModelId> selectable_models(const Unit& target, const AllocationGroup& group) {
    std::vector<ModelId> alive;
    std::vector<ModelId> wounded;
    for (const ModelId id : group.models) {
        if (const Model* m = find_model(target, id)) {
            alive.push_back(id);
            if (is_wounded(target, *m)) {
                wounded.push_back(id);
            }
        }
    }
    // "this must be a model that has lost one or more wounds if possible"
    return wounded.empty() ? alive : wounded;
}

std::vector<int> feel_no_pain_stand_in(const Unit&, ModelId, int wounds) {
    return std::vector<int>(static_cast<std::size_t>(std::max(wounds, 0)), 1);
}

int wounds_not_lost(int x, std::span<const int> dice) {
    return static_cast<int>(std::count_if(dice.begin(), dice.end(), [x](int d) { return d >= x; }));
}

WoundOrigin attack_wound_origin(const AttackProfile& profile, bool mortal) {
    const bool psychic = std::any_of(profile.attack_time_abilities.begin(), profile.attack_time_abilities.end(),
                                     [](const WeaponAbility& a) { return std::holds_alternative<ability::Psychic>(a); });
    return WoundOrigin{mortal, psychic};
}

DamageResult resolve_damage(Unit& target, ModelId model, int damage, const FeelNoPainRoller& fnp, WoundOrigin origin,
                            const FeelNoPainOf& fnp_of) {
    Model* m = find_model(target, model);
    if (m == nullptr) {
        throw std::logic_error("resolve_damage: model " + std::to_string(model.v) + " is not in unit '" +
                               target.name + "'");
    }
    DamageResult r;
    r.model = model;
    r.damage = damage;
    int lost = damage;
    // 24.12 Feel No Pain X+: "each time a model with this ability would lose a wound, roll one D6: on an X+, that wound
    // is not lost" (D-106: one D6 per wound of the damage, rolled together).
    // D-109 (M107): the model's own datasheet's (19.04: an attached unit's models each have their own).
    // D-144 follow-up: an instance with a condition ("against mortal wounds") only for wounds of that origin.
    if (const std::optional<int> x = fnp_of ? fnp_of(target, *m, origin) : model_feel_no_pain(target, *m, origin);
        x && damage > 0) {
        if (!fnp) {
            throw std::logic_error("24.12: model " + std::to_string(model.v) + " of '" + target.name +
                                   "' has Feel No Pain " + std::to_string(*x) + "+ and no roll was given");
        }
        r.feel_no_pain = fnp(target, model, damage);
        if (r.feel_no_pain.size() != static_cast<std::size_t>(damage)) {
            throw std::logic_error("24.12: one Feel No Pain roll per wound is needed");
        }
        lost = damage - wounds_not_lost(*x, r.feel_no_pain);
    }
    r.wounds_lost = std::min(lost, m->wounds_remaining);
    m->wounds_remaining -= lost;
    if (m->wounds_remaining <= 0) {
        r.destroyed = true;
        // Appendix, Destroyed: removed from the battlefield. Excess damage is lost with it.
        std::erase_if(target.models, [&](const Model& x) { return x.id == model; });
    }
    return r;
}

InflictDamageResult inflict_damage(Unit& target, std::span<const AllocationGroup> ordered_groups,
                                   std::span<const int> save_rolls, const AttackProfile& profile,
                                   const ModelChooser& choose_model, bool ask_when_forced,
                                   const DamageRoller& roll_damage, const FeelNoPainRoller& fnp,
                                   const AllocationGate& zero_damage, const DamageAdjust& adjust,
                                   const FeelNoPainOf& fnp_of) {
    InflictDamageResult out;
    std::vector<int> rolls(save_rolls.begin(), save_rolls.end());
    std::sort(rolls.begin(), rolls.end());  // lowest result(s) to highest result(s)
    const bool random_damage = !profile.damage.is_fixed();  // D-069: rolled per attack, below
    if (random_damage && !roll_damage) {
        throw std::logic_error("D-069: a random D (" + to_string(profile.damage) + ") needs a damage roller");
    }
    const int damage = random_damage ? 0 : profile.damage.fixed_value();

    for (const int roll : rolls) {
        SaveStep step;
        const std::optional<std::size_t> gi = current_allocation_group(target, ordered_groups);
        if (!gi) {
            ++out.attacks_lost;  // all models in the target unit are destroyed: excess attacks are lost
            out.steps.push_back(step);
            continue;
        }
        step.group = gi;
        const AllocationGroup& group = ordered_groups[*gi];
        step.check = check_save_roll(roll, group, profile.armour_penetration);
        if (step.check->outcome == SaveOutcome::InflictsDamage) {
            const std::vector<ModelId> options = selectable_models(target, group);
            ModelId chosen = options.front();
            if (options.size() > 1 || ask_when_forced) {
                chosen = choose_model(target, options);
                if (!contains(options, chosen)) {
                    throw std::logic_error("05.04: selected model " + std::to_string(chosen.v) +
                                           " is not a legal choice");
                }
            }
            int d = damage;
            if (zero_damage && zero_damage(out.steps.size(), target, chosen)) {
                d = 0;  // M148 (D-150): the attack's D set to 0 (app 02.02.01: final; no damage roll)
            } else if (random_damage) {
                // D-069: each attack's random D is rolled once its model is selected (05.04 Resolve Damage).
                step.damage_roll = roll_damage(profile.damage);
                d = step.damage_roll->value;
            }
            if (adjust && d > 0) d = adjust(target, chosen, d);  // M164 (D-170): as allocated to this model
            step.damage = resolve_damage(target, chosen, d, fnp,  // M104: 24.12 per wound of the attack's D
                                         attack_wound_origin(profile, false), fnp_of);  // D-144 follow-up
            out.models_destroyed += step.damage->destroyed ? 1 : 0;
        }
        out.steps.push_back(step);
    }
    return out;
}

// ---- 24.10 [DEVASTATING WOUNDS] ----

WoundSplit split_wounds(const AttackProfile& profile, const WoundRolls& rolls) {
    WoundSplit out;
    out.devastating = devastating_wounds(profile) ? rolls.critical_wounds() : 0;
    out.saves = rolls.wounds() - out.devastating;
    return out;
}

bool precision(const AttackProfile& profile) {
    return std::any_of(profile.attack_time_abilities.begin(), profile.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<ability::Precision>(a); });
}

std::vector<AllocationGroup> with_precision_group_first(std::vector<AllocationGroup> ordered,
                                                        std::optional<ModelId> character) {
    if (!character) return ordered;
    const auto it = std::find_if(ordered.begin(), ordered.end(), [&](const AllocationGroup& g) {
        return contains(g.models, *character);
    });
    if (it != ordered.end()) std::rotate(ordered.begin(), it, std::next(it));
    return ordered;
}

DevastatingWoundsResult inflict_devastating_wounds(Unit& target, int critical_wounds, const DiceExpr& damage,
                                                   const ModelChooser& choose, bool ask_when_forced,
                                                   const DamageRoller& roll_damage, std::optional<ModelId> first_to,
                                                   const FeelNoPainRoller& fnp, bool psychic,
                                                   const FeelNoPainOf& fnp_of) {
    DevastatingWoundsResult out;
    const bool random_damage = !damage.is_fixed();
    if (random_damage && !roll_damage) {
        throw std::logic_error("D-069: a random D (" + to_string(damage) + ") needs a damage roller");
    }
    for (int i = 0; i < critical_wounds; ++i) {
        std::vector<ModelId> options = mortal_wound_candidates(target);  // 06.02 Select Model
        if (options.empty()) {
            out.critical_wounds_lost = critical_wounds - i;  // the unit is destroyed
            break;
        }
        // App 24.28.01 (D-103): first the CHARACTER group selected for the [PRECISION] attack, while it stands.
        if (first_to && find_model(target, *first_to) != nullptr) options = {*first_to};
        ModelId chosen = options.front();
        if (options.size() > 1 || ask_when_forced) {
            chosen = choose(target, options);
            if (!contains(options, chosen)) {
                throw std::logic_error("06.02: selected model " + std::to_string(chosen.v) + " is not a legal choice");
            }
        }
        DevastatingStep step;
        int d = random_damage ? 0 : damage.fixed_value();
        if (random_damage) {
            step.damage_roll = roll_damage(damage);
            d = step.damage_roll->value;
        }
        // 24.10: the D mortal wounds damage this one model; those it has no wounds left for are lost.
        step.damage = resolve_damage(target, chosen, d, fnp,  // M104: 24.12 per mortal wound
                                     WoundOrigin{true, psychic}, fnp_of);  // D-144 follow-up: mortal wounds (24.10)
        out.models_destroyed += step.damage.destroyed ? 1 : 0;
        out.steps.push_back(step);
    }
    return out;
}

BatchResult resolve_attack_batch(DiceSource& dice, Unit& target, const AttackBatch& batch,
                                 const AllocationOrderChooser& choose_order, const ModelChooser& choose_model,
                                 const WoundRerollChooser& choose_rerolls, const AutomaticWoundChooser& choose_automatic) {
    if (target.models.empty()) {
        throw std::logic_error("resolve_attack_batch: target unit '" + target.name +
                               "' is destroyed (Target No Longer Eligible or Viable is not implemented)");
    }
    BatchResult r;
    r.attack_rolls = roll_random_attacks(dice, batch.random_attacks);  // D-069 (04.03): none for a fixed A
    r.attack_dice = batch.attack_dice;
    for (const AttackDiceRoll& a : r.attack_rolls) r.attack_dice += a.total();
    r.hits = make_hit_rolls(dice, batch.profile, r.attack_dice);                               // 05.01
    if (const int n = random_sustained_dice(batch.profile, r.hits); n > 0) {
        apply_random_sustained_hits(batch.profile, r.hits, roll_d6s(dice, n));  // M102 (D-104): 24.36's random X
    }
    int automatic = automatic_wounds(batch.profile, r.hits);  // 24.23
    if (lethal_choice_needed(batch.profile, r.hits)) {
        // M102 (D-104): with [DEVASTATING WOUNDS] the attacker chooses how many critical hits wound automatically.
        if (!choose_automatic) throw std::logic_error("24.23: the batch needs the attacker's choice of automatic wounds");
        automatic = std::clamp(choose_automatic(r.hits), 0, r.hits.critical_hits());
    }
    r.wounds = make_wound_rolls(dice, batch.profile, r.hits.hits(), target_toughness(target), automatic);  // 05.02
    if (twin_linked(batch.profile) && !failed_wound_rolls(r.wounds).empty()) {
        // 24.38 (D-072): the attacker picks the wound rolls to re-roll, as the engine asks.
        if (!choose_rerolls) {
            throw std::logic_error("24.38: a [TWIN-LINKED] batch with a failed wound roll needs the attacker's re-roll choice");
        }
        const std::vector<std::size_t> chosen = choose_rerolls(r.wounds);
        r.rerolls = reroll_wound_rolls(dice, batch.profile, r.wounds, chosen);
    }
    const WoundSplit split = split_wounds(batch.profile, r.wounds);  // 24.10 (D-101)
    const int wounds = split.saves;
    const DamageRoller roll = [&dice](const DiceExpr& d) { return roll_characteristic(dice, d); };  // D-069
    const FeelNoPainRoller fnp = [&dice](const Unit&, ModelId, int w) { return roll_d6s(dice, w); };  // M104: 24.12
    if (wounds == 0) {
        if (split.devastating > 0) {
            r.devastating = inflict_devastating_wounds(target, split.devastating, batch.profile.damage, choose_model,
                                                       false, roll, std::nullopt, fnp,
                                                       attack_wound_origin(batch.profile, true).psychic_attack);
        }
        return r;
    }

    // 05.03: the opposing player creates groups, declares the order, then makes the save rolls.
    const std::vector<AllocationGroup> groups = create_allocation_groups(target);
    const auto legal = legal_allocation_orders(target, groups);
    if (legal.empty()) {
        throw std::logic_error("05.03: no legal allocation order");
    }
    std::vector<std::size_t> order = legal.front();
    if (legal.size() > 1) {
        order = choose_order(target, groups, legal);
        if (const auto reason = check_allocation_order(target, groups, order)) {
            throw std::logic_error(*reason);
        }
    }
    r.allocation_order = order_groups(groups, order);
    r.save_rolls = make_save_rolls(dice, wounds);

    // 05.04
    r.damage = inflict_damage(target, r.allocation_order, r.save_rolls, batch.profile, choose_model, false, roll, fnp);
    // 24.10 / 06.02: the mortal wounds after the normal damage.
    if (split.devastating > 0) {
        r.devastating = inflict_devastating_wounds(target, split.devastating, batch.profile.damage, choose_model,
                                                   false, roll, std::nullopt, fnp,
                                                   attack_wound_origin(batch.profile, true).psychic_attack);
    }
    return r;
}

}  // namespace wh40k::core
