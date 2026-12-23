#include "head_to_head_ai.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "analysis/odds.hpp"
#include "core/geometry/units.hpp"
#include "core/rules/aircraft.hpp"
#include "core/state/queries.hpp"
#include "normal/value.hpp"

namespace wh40k::ai {

namespace {

int wounds_left(const core::Unit& u) {
    int w = 0;
    for (const core::Model& m : u.models) w += m.wounds_remaining;
    return w;
}

// What losing `damage` wounds is worth to `target`: its points share when both units have points (D-076's measure),
// else its share of 100.
double loss_value(const core::Unit& target, double damage, bool points) {
    if (points) return static_cast<double>(target.points) * damage / static_cast<double>(target.starting_wounds);
    const int w = wounds_left(target);
    return w > 0 ? 100.0 * damage / static_cast<double>(w) : 0.0;
}

client::Exchange exchange(const analysis::Volley& volley, analysis::OddsCache& cache, const core::Unit& target,
                          bool points, double scale = 1.0) {
    client::Exchange e;
    e.target_models = static_cast<int>(target.models.size());
    e.target_wounds = wounds_left(target);
    if (volley.empty()) return e;
    e.possible = true;
    if (scale <= 0.0) return e;  // every attacker gone before it fights back
    const analysis::AttackOutcome o = analysis::expected_outcome(cache, volley, analysis::snapshot_of(target, cache.records()));
    e.models_destroyed = o.models_destroyed * scale;
    e.damage = o.damage * scale;
    e.value = loss_value(target, e.damage, points);
    return e;
}

// The context of `shooter`'s shots at `target` as they stand (the bot's own next_turn_shot reading, 10.04, 10.06):
// engaged with each other, only Close-quarters Shooting; the shooter engaged with another unit, Close-quarters
// Shooting at it only for a MONSTER or VEHICLE, none otherwise; the target engaged elsewhere, marked so.
std::optional<analysis::ShotContext> shot_context(const core::GameState& state, const core::Unit& shooter,
                                                  const core::Unit& target, float gap_mm) {
    analysis::ShotContext ctx;
    const std::vector<core::UnitId> mine = core::engaged_enemy_units(state, shooter);
    if (std::find(mine.begin(), mine.end(), target.id) != mine.end()) {
        ctx.type = core::ShootingType::CloseQuarters;
        return ctx;
    }
    ctx.target_engaged = !core::engaged_enemy_units(state, target).empty();
    if (!mine.empty()) {
        if (!normal::monster_or_vehicle(shooter)) return std::nullopt;
        ctx.type = core::ShootingType::CloseQuarters;
        ctx.elsewhere = true;
        ctx.gap_mm = gap_mm;
        return ctx;
    }
    ctx.heavy = true;
    ctx.gap_mm = gap_mm;
    return ctx;
}

analysis::Volley ranged(analysis::OddsCache& cache, const core::GameState& state, const core::Unit& shooter,
                        const core::Unit& target, float gap_mm) {
    const std::optional<analysis::ShotContext> ctx = shot_context(state, shooter, target, gap_mm);
    return ctx ? analysis::unit_ranged_volley(cache, shooter, target, *ctx) : analysis::Volley{};
}

// The share of `unit`'s attacks left once it has lost `losses` (its models destroyed, expected).
double survivors(const core::Unit& unit, const client::Exchange& losses) {
    const double n = static_cast<double>(unit.models.size());
    return n > 0.0 ? std::clamp((n - losses.models_destroyed) / n, 0.0, 1.0) : 0.0;
}

// D-190 section 12: the typical units the scores measure against, on the other side from `of`. Each model's base is a
// plain 32 mm round; only the profiles and the keywords are read.
core::Model typical_model(std::uint32_t id, int toughness, int save, std::optional<int> invuln, int wounds) {
    core::Model m;
    m.id = core::ModelId{id};
    m.type_name = "Typical";
    m.characteristics.toughness = toughness;
    m.characteristics.save = save;
    m.characteristics.invuln_save = invuln;
    m.characteristics.wounds = wounds;
    m.characteristics.move_mm = 6.0f * core::MM_PER_INCH;
    m.base.diameter_mm = 32.0f;
    m.wounds_remaining = wounds;
    return m;
}

core::Unit typical_unit(const core::Unit& of, std::uint32_t id, const char* keyword, int count, int toughness, int save,
                        std::optional<int> invuln, int wounds, std::vector<core::Weapon> weapons = {}) {
    core::Unit u;
    u.id = core::UnitId{id};
    u.side = core::opponent(of.side);
    u.name = "Typical";
    u.keywords = {keyword};
    for (int i = 0; i < count; ++i) {
        core::Model m = typical_model(id * 100u + static_cast<std::uint32_t>(i), toughness, save, invuln, wounds);
        m.weapons = weapons;
        u.models.push_back(std::move(m));
    }
    u.starting_strength = count;
    return u;
}

core::Weapon typical_weapon(core::WeaponKind kind, int attacks, int skill, int strength, int ap, int damage) {
    core::WeaponProfile p;
    p.name = "Typical";
    p.kind = kind;
    if (kind == core::WeaponKind::Ranged) p.range_mm = 24.0f * core::MM_PER_INCH;
    p.attacks = core::DiceExpr::fixed(attacks);
    p.skill = skill;
    p.strength = strength;
    p.armour_penetration = ap;
    p.damage = core::DiceExpr::fixed(damage);
    core::Weapon w;
    w.name = "Typical";
    w.kind = kind;
    w.profiles = {p};
    return w;
}

// The expected share (0 to 1) of `target`'s wounds `volley` takes.
double share_taken(analysis::OddsCache& cache, const analysis::Volley& volley, const core::Unit& target) {
    const int w = wounds_left(target);
    if (volley.empty() || w <= 0) return 0.0;
    const analysis::AttackOutcome o = analysis::expected_outcome(cache, volley, analysis::snapshot_of(target));
    return std::clamp(o.damage / static_cast<double>(w), 0.0, 1.0);
}

// 23.04: no charge by an AIRCRAFT unit, and only a FLYING unit can select an AIRCRAFT unit as its charge target.
bool may_charge(const core::Unit& charger, const core::Unit& target) {
    return !core::is_aircraft(charger) && core::may_select_as_charge_target(charger, target);
}

int out_of_ten(double share) { return static_cast<int>(std::lround(std::clamp(share, 0.0, 1.0) * 10.0)); }

}  // namespace

std::optional<client::UnitScores> unit_scores(const core::Unit& unit) {
    if (unit.models.empty()) return std::nullopt;
    analysis::OddsCache cache;
    constexpr std::uint32_t kFirst = 0xFFFF0000u;  // ids no game uses
    const std::vector<core::Unit> targets{
        typical_unit(unit, kFirst, "INFANTRY", 10, 3, 5, std::nullopt, 1),  // light infantry
        typical_unit(unit, kFirst + 1, "INFANTRY", 5, 5, 3, 4, 3),          // elite infantry
        typical_unit(unit, kFirst + 2, "VEHICLE", 1, 10, 3, std::nullopt, 12),  // a battle tank
    };
    analysis::ShotContext ctx;
    ctx.gap_mm = 12.0f * core::MM_PER_INCH;
    ctx.heavy = true;  // no move: 24.16 [HEAVY]'s condition met
    client::UnitScores s;
    double ranged = 0.0;
    double melee = 0.0;
    // "-" only with no weapon of that kind: a ranged weapon out of the 12" (or spent) scores 0, not "-".
    const auto has_kind = [&unit](core::WeaponKind kind) {
        return std::any_of(unit.models.begin(), unit.models.end(), [kind](const core::Model& m) {
            return std::any_of(m.weapons.begin(), m.weapons.end(), [kind](const core::Weapon& w) {
                return std::any_of(w.profiles.begin(), w.profiles.end(),
                                   [kind](const core::WeaponProfile& p) { return p.kind == kind; });
            });
        });
    };
    const bool any_ranged = has_kind(core::WeaponKind::Ranged);
    const bool any_melee = has_kind(core::WeaponKind::Melee);
    for (const core::Unit& t : targets) {
        const analysis::Volley r = analysis::unit_ranged_volley(cache, unit, t, ctx);
        const analysis::Volley m = analysis::unit_melee_volley(cache, unit, t);
        ranged += share_taken(cache, r, t);
        melee += share_taken(cache, m, t);
    }
    if (any_ranged) s.shooting = out_of_ten(ranged / 3.0);
    if (any_melee) s.melee = out_of_ten(melee / 3.0);
    using core::WeaponKind;
    const std::vector<core::Unit> attackers{
        typical_unit(unit, kFirst + 3, "INFANTRY", 10, 4, 3, std::nullopt, 2,
                     {typical_weapon(WeaponKind::Ranged, 2, 3, 4, 0, 1)}),  // riflemen
        typical_unit(unit, kFirst + 4, "INFANTRY", 5, 4, 3, std::nullopt, 2,
                     {typical_weapon(WeaponKind::Ranged, 2, 3, 9, -2, 3)}),  // heavy weapons
        typical_unit(unit, kFirst + 5, "INFANTRY", 10, 5, 3, std::nullopt, 2,
                     {typical_weapon(WeaponKind::Melee, 3, 3, 5, -1, 1)}),  // elite fighters
    };
    double kept = 0.0;
    for (std::size_t i = 0; i < attackers.size(); ++i) {
        const analysis::Volley v = i < 2 ? analysis::unit_ranged_volley(cache, attackers[i], unit, ctx)
                                         : analysis::unit_melee_volley(cache, attackers[i], unit);
        kept += 1.0 - share_taken(cache, v, unit);
    }
    s.toughness = out_of_ten(kept / 3.0);
    return s;
}

std::optional<client::HeadToHead> head_to_head(const core::GameState& state, core::UnitId yours, core::UnitId theirs) {
    const core::Unit* a = state.find_unit(yours);
    const core::Unit* b = state.find_unit(theirs);
    if (a == nullptr || b == nullptr || a->models.empty() || b->models.empty() || a->side == b->side) return std::nullopt;
    analysis::OddsCache cache;
    cache.set_records(analysis::records_view(state, 1.0));
    const bool points = a->points > 0 && b->points > 0 && a->starting_wounds > 0 && b->starting_wounds > 0;
    client::HeadToHead h;
    h.yours = yours;
    h.theirs = theirs;
    h.distance_mm = core::unit_distance(*a, *b).value_or(0.0f);
    h.you_shoot = exchange(ranged(cache, state, *a, *b, h.distance_mm), cache, *b, points);
    h.they_shoot = exchange(ranged(cache, state, *b, *a, h.distance_mm), cache, *a, points);
    const analysis::Volley a_melee = analysis::unit_melee_volley(cache, *a, *b);
    const analysis::Volley b_melee = analysis::unit_melee_volley(cache, *b, *a);
    // 23.04: a charge the rules don't allow (by an AIRCRAFT unit, or at one by a unit that can't FLY) is no trade at all.
    const analysis::Volley none;
    const bool a_charges = may_charge(*a, *b);
    const bool b_charges = may_charge(*b, *a);
    h.you_charge = exchange(a_charges ? a_melee : none, cache, *b, points);
    h.they_hit_back = exchange(a_charges ? b_melee : none, cache, *a, points, survivors(*b, h.you_charge));
    h.they_charge = exchange(b_charges ? b_melee : none, cache, *a, points);
    h.you_hit_back = exchange(b_charges ? a_melee : none, cache, *b, points, survivors(*a, h.they_charge));
    return h;
}

}  // namespace wh40k::ai
