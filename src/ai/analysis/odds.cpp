#include "analysis/odds.hpp"

#include "core/rules/core_abilities.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

#include "core/dice/dice.hpp"
#include "core/geometry/distance.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/weapon_abilities.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/queries.hpp"

namespace wh40k::ai::analysis {

namespace {

// M107 (D-109): a copy of `unit` with only what the attack sequence and 06.02 read: the models (no names or weapons),
// CHARACTER per part (05.03's groups, 06.02's order), 24.12 Feel No Pain per part when `feel_no_pain`, and the attached
// parts themselves (19.02's T, the bodyguard models). Cheap to copy per sample.
core::Unit stripped_for_attacks(const core::Unit& unit, bool feel_no_pain) {
    const auto only = [feel_no_pain](const std::vector<std::string>& keywords, const std::vector<core::AbilityText>& abilities,
                                     std::vector<std::string>& kept_keywords, std::vector<core::AbilityText>& kept_abilities) {
        core::Unit plain;
        plain.keywords = keywords;
        if (core::has_keyword(plain, "Character")) kept_keywords = {"Character"};
        if (!feel_no_pain) return;
        for (const core::AbilityText& a : abilities) {
            if (a.ability && std::holds_alternative<core::unit_ability::FeelNoPain>(*a.ability)) kept_abilities.push_back(a);
        }
    };
    core::Unit stripped;
    stripped.id = unit.id;
    stripped.side = unit.side;
    only(unit.keywords, unit.abilities, stripped.keywords, stripped.abilities);
    for (const core::AttachedUnit& part : unit.attached) {
        core::AttachedUnit p;
        p.role = part.role;
        p.joined_to = part.joined_to;
        p.models = part.models;
        only(part.keywords, part.abilities, p.keywords, p.abilities);
        stripped.attached.push_back(std::move(p));
    }
    stripped.models = unit.models;
    for (core::Model& m : stripped.models) {
        m.weapons.clear();
        m.type_name.clear();
        // M163 (D-169): without Feel No Pain the records' grants of it go too (the hazard and mortal-wound sums count
        // it themselves; a grant left on the copy made core ask for a roll none of them gives).
        if (!feel_no_pain) {
            std::erase_if(m.granted, [](const core::GrantedRule& g) {
                return g.ability && g.ability->ability &&
                       std::holds_alternative<core::unit_ability::FeelNoPain>(*g.ability->ability);
            });
        }
    }
    return stripped;
}

constexpr int kFaces = 6;  // a D6 (01.05): the faces each per-die chance is counted over

// ---- per-die chances from core's roll functions ----

// M154 (D-156): the records' mandatory re-rolls of 1s (D-149: the roller's RollDice{Reroll}) on this profile's hit and
// wound rolls, read only with the records' state (OddsCache::records).
struct OnesRerolls {
    bool hit = false;
    bool wound = false;
};

OnesRerolls ones_rerolls(const core::AttackProfile& profile, const core::GameState* records) {
    OnesRerolls out;
    if (records == nullptr) return out;
    for (const core::RuleBlockRef& ref : profile.roll_rules) {
        const auto* r = std::get_if<core::RecordReroll>(&core::record_block(*records, ref));
        if (r == nullptr || r->dice != core::RecordDice::Ones || core::roll_rule_optional(*records, ref)) continue;
        if (r->roll == core::RecordRoll::Hit) out.hit = true;
        if (r->roll == core::RecordRoll::Wound) out.wound = true;
    }
    return out;
}

HitWoundOdds derive_hit_wound(const core::AttackProfile& profile, int toughness, const core::GameState* records) {
    HitWoundOdds o;
    // M154 (D-156): a die showing 1 is re-rolled once (01.05.02): its chance is the 1's sixth times a fresh die's.
    const OnesRerolls ones = ones_rerolls(profile, records);
    if (ones.hit || ones.wound) {
        std::array<double, kFaces + 1> hit{};
        std::array<double, kFaces + 1> crit_hit{};
        std::array<double, kFaces + 1> wound{};
        std::array<double, kFaces + 1> crit_wound{};
        for (int face = 1; face <= kFaces; ++face) {
            core::ScriptedDice hit_die{face};
            const core::HitRolls h = core::make_hit_rolls(hit_die, profile, 1);
            hit[static_cast<std::size_t>(face)] = h.rolled_hits();
            crit_hit[static_cast<std::size_t>(face)] = h.critical_hits();
            core::ScriptedDice wound_die{face};
            const core::WoundRolls w = core::make_wound_rolls(wound_die, profile, 1, toughness);
            wound[static_cast<std::size_t>(face)] = w.wounds();
            crit_wound[static_cast<std::size_t>(face)] = w.critical_wounds();
        }
        const auto chance = [](const std::array<double, kFaces + 1>& per_face, bool reroll_ones) {
            double fresh = 0.0;
            for (int f = 1; f <= kFaces; ++f) fresh += per_face[static_cast<std::size_t>(f)] / kFaces;
            if (!reroll_ones) return fresh;
            return fresh - per_face[1] / kFaces + fresh / kFaces;  // a 1 rolled again
        };
        const bool hit_ones = ones.hit && !profile.torrent;  // [TORRENT] makes no hit roll (24.37)
        o.hit = chance(hit, hit_ones);
        o.critical_hit = chance(crit_hit, hit_ones);
        o.wound = chance(wound, ones.wound);
        o.critical_wound = chance(crit_wound, ones.wound);
    } else {
        for (int face = 1; face <= kFaces; ++face) {
            core::ScriptedDice hit_die{face};  // [TORRENT] rolls nothing; the face is simply unused
            const core::HitRolls h = core::make_hit_rolls(hit_die, profile, 1);
            o.hit += h.rolled_hits();  // 24.36's extra hits are counted separately (`sustained`)
            o.critical_hit += h.critical_hits();
            core::ScriptedDice wound_die{face};
            const core::WoundRolls w = core::make_wound_rolls(wound_die, profile, 1, toughness);
            o.wound += w.wounds();
            o.critical_wound += w.critical_wounds();
        }
        o.hit /= kFaces;
        o.critical_hit /= kFaces;
        o.wound /= kFaces;
        o.critical_wound /= kFaces;
    }
    o.sustained = core::sustained_hits(profile);
    o.sustained_random = core::random_sustained_hits(profile);  // M102 (D-104)
    o.devastating = core::devastating_wounds(profile);  // 24.10 (M99)
    o.lethal = core::lethal_hits(profile);              // 24.23 (M100)
    if (core::twin_linked(profile)) {
        // 24.38 (M61, D-072): the bot re-rolls every failed wound roll and no other. Each first face, then each face of
        // a failed one's re-roll, through core's own functions: P(wound) = p + (1 - p)p and P(critical wound) =
        // c + (1 - p)c exactly. Profiles without the ability keep the arithmetic above unchanged.
        double wound = 0.0;
        double critical = 0.0;
        for (int first = 1; first <= kFaces; ++first) {
            core::ScriptedDice first_die{first};
            core::WoundRolls w = core::make_wound_rolls(first_die, profile, 1, toughness);
            const std::vector<std::size_t> failed = core::failed_wound_rolls(w);
            if (failed.empty()) {
                wound += static_cast<double>(w.wounds()) / kFaces;
                critical += static_cast<double>(w.critical_wounds()) / kFaces;
                continue;
            }
            for (int second = 1; second <= kFaces; ++second) {
                core::WoundRolls again = w;
                core::ScriptedDice second_die{second};
                (void)core::reroll_wound_rolls(second_die, profile, again, failed);
                wound += static_cast<double>(again.wounds()) / (kFaces * kFaces);
                critical += static_cast<double>(again.critical_wounds()) / (kFaces * kFaces);
            }
        }
        o.wound = wound;
        o.critical_wound = critical;
        o.twin_linked = true;
    }
    return o;
}

// P(exactly k successes in n tries, each with chance p).
double binomial(int n, int k, double p) {
    if (k < 0 || k > n) return 0.0;
    double c = 1.0;
    for (int i = 1; i <= k; ++i) c = c * static_cast<double>(n - k + i) / static_cast<double>(i);
    return c * std::pow(p, k) * std::pow(1.0 - p, n - k);
}

int opt_or(const std::optional<int>& v) { return v ? *v : -1; }

// M102 (D-104): a random X in a cache key: 0 for none.
int random_x_key(const std::optional<core::DiceExpr>& x) {
    return x ? 1 + x->num_dice * 1000 + x->sides * 100 + x->modifier : 0;
}

bool is_close_quarters(const core::WeaponProfile& p) { return p.has<core::ability::CloseQuarters>(); }

// 10.05 / 10.06 (strategic knowledge for hypothetical situations; the live state uses shot_options).
bool allowed_for_type(const core::Unit& unit, const core::Model& model, const core::WeaponProfile& p,
                      core::ShootingType type) {
    switch (type) {
        case core::ShootingType::Normal: return true;
        case core::ShootingType::Assault: return p.has<core::ability::Assault>();
        case core::ShootingType::CloseQuarters: return is_close_quarters(p) || core::is_monster_or_vehicle(unit, model);
        case core::ShootingType::Snap: return true;  // 15.09: an unengaged unit shoots as 04 describes (D-097)
        case core::ShootingType::Indirect: return true;  // 10.07 (M101): every ranged weapon, as Normal shooting
    }
    return false;
}

// M154 (D-156): the same with the abilities in play (the records' grants: [ASSAULT], [CLOSE-QUARTERS]).
bool allowed_with(const core::Unit& unit, const core::Model& model, const core::WeaponAbilities& abilities,
                  core::ShootingType type) {
    switch (type) {
        case core::ShootingType::Normal: return true;
        case core::ShootingType::Assault: return abilities.has<core::ability::Assault>();
        case core::ShootingType::CloseQuarters:
            return abilities.has<core::ability::CloseQuarters>() || core::is_monster_or_vehicle(unit, model);
        case core::ShootingType::Snap: return true;
        case core::ShootingType::Indirect: return true;
    }
    return false;
}

// 17.03 / 10.06: a MONSTER/VEHICLE unit (any of its models), as the engine's shooting rules test it.
bool unit_is_monster_or_vehicle(const core::Unit& unit) {
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&unit](const core::Model& m) { return core::is_monster_or_vehicle(unit, m); });
}

// D-077 (M68): the engagement facts of a hypothetical shot (ShotContext), as the engine's target_problem and
// make_weapon_selections read them from a state (04.02, 10.06, 17.03, D-073).
struct EngagementFacts {
    bool close_quarters = false;  // close-quarters shooting (10.06)
    bool with_target = false;     // the shooter is engaged with the target
    bool target_engaged = false;  // the target is engaged (with the shooter or another unit)
    bool target_mv = false;       // the target is a MONSTER/VEHICLE unit (only read, and only worked out, when engaged)
};

EngagementFacts facts_of(const ShotContext& context, const core::Unit& target) {
    EngagementFacts f;
    f.close_quarters = context.type == core::ShootingType::CloseQuarters;
    f.with_target = f.close_quarters && !context.elsewhere;
    f.target_engaged = context.target_engaged || f.with_target;
    f.target_mv = f.target_engaged && unit_is_monster_or_vehicle(target);
    return f;
}

// 04.02 / 10.06 / 17.03: may this model's profile target the unit (the target rules of the engine's target_ok, without
// range and visibility, which the caller and the state judge)?
bool target_allowed(const EngagementFacts& f, bool mv_model, const core::WeaponProfile& p) {
    const bool blast = p.has<core::ability::Blast>();
    if (f.close_quarters && !mv_model) {
        if (!f.with_target) return false;  // 10.06: only enemy units engaged with its unit
    } else if (f.close_quarters && f.with_target) {
        if (blast) return false;  // 10.06: [BLAST] can't target a unit its unit is engaged with
    } else if (f.target_engaged && !f.target_mv) {
        return false;  // 04.02 (17.03: an engaged MONSTER/VEHICLE unit can be targeted)
    }
    return !(blast && f.target_engaged && f.target_mv);  // 17.03, Rules Appendix FAQ (D-073)
}

// M145 (D-147): the -1s to hit of make_weapon_selections, from core's own rule (10.06, 17.03, D-073), recorded on the
// hypothetical selection as the engine records them.
void record_hit_rules(core::WeaponSelection& sel, const EngagementFacts& f, bool mv_model,
                      const core::WeaponProfile& p) {
    core::HitRuleFacts h;
    h.close_quarters_monster_vehicle_model = f.close_quarters && mv_model;
    h.target_engaged_monster_vehicle = f.target_mv && f.target_engaged;
    h.close_quarters_at_engaged = is_close_quarters(p) && f.with_target;
    for (const core::HitModifierRule r : core::hit_modifier_rules_for(h)) {
        sel.hit_modifier -= 1;
        sel.hit_modifier_rules.push_back(r);
    }
}

void add_to_volley(Volley& volley, const core::AttackProfile& profile, int dice,
                   const std::vector<core::DiceExpr>& random = {}) {
    if (dice <= 0 && random.empty()) return;
    for (VolleyBatch& b : volley) {
        if (b.profile == profile) {  // D-006: identical attacks are one batch
            b.attack_dice += dice;
            b.random_attacks.insert(b.random_attacks.end(), random.begin(), random.end());  // D-069
            return;
        }
    }
    volley.push_back(VolleyBatch{profile, dice, random});
}

Volley to_volley(std::span<const core::AttackBatch> batches) {
    Volley v;
    for (const core::AttackBatch& b : batches) v.push_back(volley_batch(b));
    return v;
}

// D-069: [a + b] = sum of P(a) P(b).
std::vector<double> convolve(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.empty() || b.empty()) return {};
    std::vector<double> out(a.size() + b.size() - 1, 0.0);
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i] == 0.0) continue;
        for (std::size_t j = 0; j < b.size(); ++j) out[i + j] += a[i] * b[j];
    }
    return out;
}

// One candidate weapon of a model: its value alone against the fresh target.
template <typename Decl>
struct Candidate {
    Decl decl;
    double value = 0.0;
    bool close_quarters = false;
    std::size_t weapon = 0;
};

// 24.07 for one model: the best profile per weapon, then the better of its [CLOSE-QUARTERS] set and its other
// set (or every weapon when 24.07 does not apply). Ties keep the earlier option.
template <typename Decl>
std::vector<Decl> pick_model_set(const std::vector<Candidate<Decl>>& cands, bool one_set_only) {
    std::vector<Candidate<Decl>> best;  // per weapon
    for (const auto& c : cands) {
        auto it = std::find_if(best.begin(), best.end(), [&](const auto& b) { return b.weapon == c.weapon; });
        if (it == best.end()) {
            best.push_back(c);
        } else if (c.value > it->value) {
            *it = c;
        }
    }
    double cq = 0.0;
    double other = 0.0;
    bool any_cq = false;
    bool any_other = false;
    for (const auto& b : best) {
        (b.close_quarters ? cq : other) += b.value;
        (b.close_quarters ? any_cq : any_other) = true;
    }
    const bool use_cq = any_cq && (!any_other || cq > other);
    std::vector<Decl> out;
    for (const auto& b : best) {
        if (!one_set_only || b.close_quarters == use_cq) out.push_back(b.decl);
    }
    return out;
}

}  // namespace

// ---- OddsCache ----

const HitWoundOdds& OddsCache::hit_wound(const core::AttackProfile& profile, int toughness) {
    ++lookups_;
    const HitWoundKey key{opt_or(profile.skill), profile.torrent,         profile.strength, profile.hit_modifier,
                          profile.wound_modifier,  toughness, core::sustained_hits(profile),
                          core::twin_linked(profile), profile.snap_shooting, profile.critical_wound_on,
                          core::devastating_wounds(profile), core::lethal_hits(profile),
                          profile.unmodified_hit_fails_to, random_x_key(core::random_sustained_hits(profile))};
    std::deque<HitWoundEntry>& entries = hit_wound_[key];
    for (const HitWoundEntry& e : entries) {
        if (e.toughness == toughness && e.profile == profile) return e.odds;
    }
    ++computed_;
    entries.push_back(HitWoundEntry{profile, toughness, derive_hit_wound(profile, toughness, records_)});
    return entries.back().odds;
}

double OddsCache::unsaved(const core::AllocationGroup& group, int armour_penetration) {
    ++lookups_;
    const SaveKey key{armour_penetration, opt_or(group.save), opt_or(group.invuln_save)};
    auto it = saves_.find(key);
    if (it == saves_.end()) {
        ++computed_;
        int damaging = 0;
        for (int face = 1; face <= kFaces; ++face) {
            if (core::check_save_roll(face, group, armour_penetration).outcome == core::SaveOutcome::InflictsDamage) {
                ++damaging;
            }
        }
        it = saves_.emplace(key, static_cast<double>(damaging) / kFaces).first;
    }
    return it->second;
}

const std::vector<double>& OddsCache::value_pmf(const core::DiceExpr& expr) {
    ++lookups_;
    const ExprKey key{expr.num_dice, expr.sides, expr.modifier, expr.divide};
    auto it = values_.find(key);
    if (it == values_.end()) {
        ++computed_;
        std::vector<double> pmf{1.0};  // the sum of no dice is 0
        if (expr.num_dice > 0) {
            // One die of the expression, through core's own roll (01.05: a D3 halves the D6, rounding up).
            const core::DiceExpr one{1, expr.sides, 0};
            std::vector<double> die(static_cast<std::size_t>(one.max_value()) + 1, 0.0);
            for (int face = 1; face <= kFaces; ++face) {
                core::ScriptedDice d{face};
                die[static_cast<std::size_t>(core::roll_characteristic(d, one).value)] += 1.0 / kFaces;
            }
            for (int i = 0; i < expr.num_dice; ++i) pmf = convolve(pmf, die);
        }
        std::vector<double> shifted(static_cast<std::size_t>(std::max(0, static_cast<int>(expr.modifier))), 0.0);
        shifted.insert(shifted.end(), pmf.begin(), pmf.end());
        if (expr.num_dice > 0 && expr.modifier < 0) {
            // D-183: a random value a rule subtracts from ("D6-1"), at least 1 once rolled (02.02.01), as core rolls it
            // (characteristic_from_faces).
            shifted.assign(static_cast<std::size_t>(std::max(1, static_cast<int>(pmf.size()) - 1 + expr.modifier)) + 1, 0.0);
            for (std::size_t v = 0; v < pmf.size(); ++v) {
                if (pmf[v] != 0.0) shifted[static_cast<std::size_t>(std::max(1, static_cast<int>(v) + expr.modifier))] += pmf[v];
            }
        }
        if (expr.divide > 1) {
            // M161 (D-167, G5): a random value halved once rolled (DiceExpr::divided, rounding up).
            std::vector<double> divided(static_cast<std::size_t>(expr.divided(static_cast<int>(shifted.size()) - 1)) + 1,
                                        0.0);
            for (std::size_t v = 0; v < shifted.size(); ++v) {
                if (shifted[v] != 0.0) divided[static_cast<std::size_t>(expr.divided(static_cast<int>(v)))] += shifted[v];
            }
            shifted = std::move(divided);
        }
        it = values_.emplace(key, std::move(shifted)).first;
    }
    return it->second;
}

const std::vector<double>& OddsCache::sum_pmf(std::span<const core::DiceExpr> exprs) {
    ++lookups_;
    std::vector<ExprKey> key;
    for (const core::DiceExpr& e : exprs) key.emplace_back(e.num_dice, e.sides, e.modifier, e.divide);
    std::sort(key.begin(), key.end());
    auto it = sums_.find(key);
    if (it == sums_.end()) {
        ++computed_;
        std::vector<double> pmf{1.0};
        for (const core::DiceExpr& e : exprs) pmf = convolve(pmf, value_pmf(e));
        it = sums_.emplace(std::move(key), std::move(pmf)).first;
    }
    return it->second;
}

double pmf_mean(const std::vector<double>& pmf) {
    double m = 0.0;
    for (std::size_t v = 0; v < pmf.size(); ++v) m += static_cast<double>(v) * pmf[v];
    return m;
}

VolleyBatch volley_batch(const core::AttackBatch& batch) {
    VolleyBatch v{batch.profile, batch.attack_dice, {}};
    for (const core::RandomAttackDice& r : batch.random_attacks) {
        v.attack_dice += r.bonus;  // D-069: added after the roll; the same count either way
        // M102 (D-104): a fixed A rolled only for its random [RAPID FIRE] X is known; the X is one more expression.
        if (r.attacks.is_fixed()) {
            v.attack_dice += r.attacks.modifier;
        } else {
            v.random_attacks.push_back(r.attacks);
        }
        if (r.rapid_fire) v.random_attacks.push_back(*r.rapid_fire);
    }
    return v;
}

bool lethal_automatic_better(const HitWoundOdds& hw, double unsaved) {
    return unsaved >= hw.critical_wound + (hw.wound - hw.critical_wound) * unsaved;
}

bool lethal_automatic_better(OddsCache& cache, const core::AttackProfile& profile, const core::Unit& target) {
    if (target.models.empty()) return true;
    const TargetSnapshot snap = snapshot_of(target);
    const HitWoundOdds& hw = cache.hit_wound(profile, snap.toughness);
    return lethal_automatic_better(hw, cache.unsaved(snap.groups[snap.slots[0].group], profile.armour_penetration));
}

// ---- TargetSnapshot ----

int TargetSnapshot::wounds_left() const noexcept {
    int total = 0;
    for (const Slot& s : slots) total += s.wounds_left;
    return total;
}

const core::GameState* records_view(const core::GameState& state, double key) {
    return key > 0.0 && core::records_in_play(state) ? &state : nullptr;
}

TargetSnapshot snapshot_of(const core::Unit& target, const core::GameState* records) {
    if (target.models.empty()) return {};
    return snapshot_of(target, records,
                       records != nullptr ? core::create_allocation_groups(*records, target)
                                          : core::create_allocation_groups(target));
}

TargetSnapshot snapshot_of(const core::Unit& target, const core::GameState* records,
                           const std::vector<core::AllocationGroup>& groups) {
    TargetSnapshot snap;
    if (target.models.empty()) return snap;
    // M154 (D-156): with the records in play, the state forms (19.02's T with the records' modifiers, the groups' Sv).
    snap.toughness = records != nullptr ? core::target_toughness(*records, target) : core::target_toughness(target);
    // M104 (D-106): 24.12. M107 (D-109): an attached unit's best among its models' own (an approximation for a unit
    // whose models' Feel No Pain differ; none of our datasheets has one). D-144 follow-up: against a normal attack's
    // wounds (one "against mortal wounds" or "against psychic attacks" is not counted: an approximation of the odds).
    // M168 (D-174): with the records in play, the state form (a conditional grant read now).
    snap.feel_no_pain = (records != nullptr ? core::unit_feel_no_pain(*records, target) : core::unit_feel_no_pain(target))
                            .value_or(0);
    // D-273: the first legal order, built without listing them all (a unit of CHARACTER models has one group each).
    snap.groups = core::order_groups(groups, core::first_legal_allocation_order(target, groups));
    for (std::size_t g = 0; g < snap.groups.size(); ++g) {
        // 05.04 Select Model: a model that has lost wounds first, then the others (any order: same W and Sv).
        for (const bool wounded_pass : {true, false}) {
            for (const core::ModelId id : snap.groups[g].models) {
                const core::Model* m = core::find_model(target, id);
                if (m == nullptr) continue;
                const bool wounded = m->wounds_remaining < m->characteristics.wounds;
                if (wounded != wounded_pass) continue;
                snap.slots.push_back(TargetSnapshot::Slot{m->wounds_remaining, m->characteristics.wounds, g});
            }
        }
    }
    return snap;
}

TargetSnapshot snapshot_with_models(const core::Unit& target, int models) {
    core::Unit copy = target;
    const auto n = static_cast<std::size_t>(std::clamp(models, 0, static_cast<int>(copy.models.size())));
    copy.models.resize(n);
    for (core::Model& m : copy.models) {
        m.wounds_remaining = m.characteristics.wounds;
        m.weapons.clear();
    }
    return snapshot_of(copy);
}

// ---- the exact outcome ----

AttackOutcome expected_outcome(OddsCache& cache, std::span<const VolleyBatch> volley, const TargetSnapshot& target) {
    AttackOutcome out;
    const std::size_t slots = target.slots.size();
    out.models_destroyed_pmf.assign(slots + 1, 0.0);
    if (slots == 0) {
        out.models_destroyed_pmf[0] = 1.0;
        return out;
    }
    int max_w = 0;
    for (const auto& s : target.slots) max_w = std::max(max_w, s.wounds_left);
    const std::size_t width = static_cast<std::size_t>(max_w) + 1;
    // dist[s * width + w]: s models destroyed, the front model (slot s) has w wounds left.
    std::vector<double> dist((slots + 1) * width, 0.0);
    std::vector<double> next(dist.size(), 0.0);
    dist[static_cast<std::size_t>(target.slots[0].wounds_left)] = 1.0;

    for (const VolleyBatch& batch : volley) {
        const bool random_a = !batch.random_attacks.empty();  // D-069
        if (batch.attack_dice <= 0 && !random_a) continue;
        const HitWoundOdds& hw = cache.hit_wound(batch.profile, target.toughness);
        // M102 (D-104): with [DEVASTATING WOUNDS] too, the critical hits wound automatically only when the bot would
        // choose it (lethal_automatic_better, against the front model's group).
        const bool lethal =
            hw.lethal && (!hw.devastating ||
                          lethal_automatic_better(hw, cache.unsaved(target.groups[target.slots[0].group],
                                                                    batch.profile.armour_penetration)));
        // D-069: a random D branches over its values; a fixed one takes the single transition it always did.
        const bool random_d = !batch.profile.damage.is_fixed();
        const int damage = random_d ? 0 : batch.profile.damage.fixed_value();
        const std::vector<double>* d_pmf = random_d ? &cache.value_pmf(batch.profile.damage) : nullptr;
        // D-069: the random A's dice, P(n) for n = 0..; and their mean, for the expected counts.
        const std::vector<double>* a_pmf = random_a ? &cache.sum_pmf(batch.random_attacks) : nullptr;
        const double extra_dice = random_a ? pmf_mean(*a_pmf) : 0.0;
        // `mass` lands on slot s, which had w wounds left, after `d` damage: the excess is lost if it is destroyed
        // (05.04, Appendix: Destroyed).
        const auto land_lost = [&](std::vector<double>& to, std::size_t s, std::size_t w, int d, double mass) {
            const int left = static_cast<int>(w) - d;
            if (left > 0) {
                to[s * width + static_cast<std::size_t>(left)] += mass;
            } else {
                const std::size_t ns = s + 1;
                const std::size_t nw = ns < slots ? static_cast<std::size_t>(target.slots[ns].wounds_left) : 0;
                to[ns * width + nw] += mass;
            }
        };
        // M104 (D-106): 24.12 Feel No Pain: each of the d wounds is lost with chance (X - 1) / 6, independently.
        const double fnp_lost = target.feel_no_pain > 0 ? (target.feel_no_pain - 1) / static_cast<double>(kFaces) : 1.0;
        const auto land = [&](std::vector<double>& to, std::size_t s, std::size_t w, int d, double mass) {
            if (target.feel_no_pain <= 0) {
                land_lost(to, s, w, d, mass);
                return;
            }
            to[s * width + w] += mass * binomial(d, 0, fnp_lost);  // every wound not lost
            for (int k = 1; k <= d; ++k) land_lost(to, s, w, k, mass * binomial(d, k, fnp_lost));
        };
        // One step that inflicts damage on slot s with chance chance[its group]: from -> to.
        const auto apply_one = [&](const std::vector<double>& from, std::vector<double>& to,
                                   const std::vector<double>& chance) {
            std::fill(to.begin(), to.end(), 0.0);
            to[slots * width] += from[slots * width];  // the unit is destroyed: excess attacks are lost
            for (std::size_t s = 0; s < slots; ++s) {
                const double qs = chance[target.slots[s].group];
                for (std::size_t w = 1; w < width; ++w) {
                    const double p = from[s * width + w];
                    if (p == 0.0) continue;
                    to[s * width + w] += p * (1.0 - qs);
                    if (d_pmf == nullptr) {
                        land(to, s, w, damage, p * qs);
                    } else {
                        for (std::size_t d = 1; d < d_pmf->size(); ++d) {
                            if ((*d_pmf)[d] != 0.0) land(to, s, w, static_cast<int>(d), p * qs * (*d_pmf)[d]);
                        }
                    }
                }
            }
        };
        // The batch's dice, one die at a time: the fixed ones, then (D-069) the random A's, each count weighted by its
        // chance (04.03).
        const auto run_dice = [&](const auto& one_die) {
            for (int die = 0; die < batch.attack_dice; ++die) one_die();
            if (!random_a) return;
            std::vector<double> mix(dist.size(), 0.0);
            for (std::size_t i = 0; i < dist.size(); ++i) mix[i] = (*a_pmf)[0] * dist[i];
            for (std::size_t n = 1; n < a_pmf->size(); ++n) {
                one_die();
                const double pn = (*a_pmf)[n];
                if (pn == 0.0) continue;
                for (std::size_t i = 0; i < dist.size(); ++i) mix[i] += pn * dist[i];
            }
            dist.swap(mix);
        };
        if (hw.sustained > 0 || hw.sustained_random) {
            // 24.36 (M60): a die scores 0, 1 or 1 + X hits; each hit wounds and gets past the save independently.
            // P(k wounds from one die), then k one-wound steps (the front model can change between them).
            // M102 (D-104): a random X mixes over its values (rolled per critical hit).
            const std::vector<double>* x_pmf = hw.sustained_random ? &cache.value_pmf(*hw.sustained_random) : nullptr;
            const int x = x_pmf != nullptr ? static_cast<int>(x_pmf->size()) - 1 : hw.sustained;
            const double normal = hw.hit - hw.critical_hit;
            std::vector<double> pk(static_cast<std::size_t>(x) + 2, 0.0);
            pk[0] = 1.0 - hw.hit;
            for (int k = 0; k <= x + 1; ++k) {
                // 24.23 (M100): a lethal critical hit is one automatic wound and X hits that roll to wound.
                double critical = 0.0;
                if (x_pmf == nullptr) {
                    critical = lethal ? binomial(x, k - 1, hw.wound) : binomial(x + 1, k, hw.wound);
                } else {
                    for (std::size_t v = 0; v < x_pmf->size(); ++v) {
                        const double p = (*x_pmf)[v];
                        if (p == 0.0) continue;
                        const int xv = static_cast<int>(v);
                        critical += p * (lethal ? binomial(xv, k - 1, hw.wound) : binomial(xv + 1, k, hw.wound));
                    }
                }
                pk[static_cast<std::size_t>(k)] += normal * binomial(1, k, hw.wound) + hw.critical_hit * critical;
            }
            std::vector<double> u(target.groups.size(), 0.0);  // P(one wound gets past the save | group)
            for (std::size_t g = 0; g < u.size(); ++g) {
                u[g] = cache.unsaved(target.groups[g], batch.profile.armour_penetration);
                // 24.10 (M99): a critical wound makes no save roll. Of the wounds, the share that is critical always
                // inflicts damage.
                if (hw.devastating && hw.wound > 0.0) {
                    u[g] = ((hw.wound - hw.critical_wound) * u[g] + hw.critical_wound) / hw.wound;
                }
            }
            const double hits_per_die =
                x_pmf != nullptr ? hw.hit + pmf_mean(*x_pmf) * hw.critical_hit : hw.hit + x * hw.critical_hit;
            // 24.23 (M100): the wounds of one die; a lethal critical hit's own hit wounds without a roll.
            const double wounds_per_die =
                lethal ? (hits_per_die - hw.critical_hit) * hw.wound + hw.critical_hit : hits_per_die * hw.wound;
            out.attack_dice += batch.attack_dice;
            out.hits += batch.attack_dice * hits_per_die;
            out.wounds += batch.attack_dice * wounds_per_die;
            out.unsaved += batch.attack_dice * wounds_per_die * u[target.slots[0].group];
            if (random_a) {
                out.attack_dice += extra_dice;
                out.hits += extra_dice * hits_per_die;
                out.wounds += extra_dice * wounds_per_die;
                out.unsaved += extra_dice * wounds_per_die * u[target.slots[0].group];
            }
            std::vector<double> step(dist.size(), 0.0);
            std::vector<double> acc(dist.size(), 0.0);
            run_dice([&]() {
                for (std::size_t i = 0; i < dist.size(); ++i) acc[i] = pk[0] * dist[i];
                for (int k = 1; k <= x + 1; ++k) {
                    // One more wound: dist -> step (the same transition as below, with u for the slot's group).
                    apply_one(dist, step, u);
                    dist.swap(step);
                    for (std::size_t i = 0; i < dist.size(); ++i) acc[i] += pk[static_cast<std::size_t>(k)] * dist[i];
                }
                dist.swap(acc);
            });
            continue;
        }
        {
            std::vector<double> q(target.groups.size(), 0.0);  // P(one die inflicts damage | group)
            for (std::size_t g = 0; g < q.size(); ++g) {
                q[g] = hw.hit * hw.wound * cache.unsaved(target.groups[g], batch.profile.armour_penetration);
                // 24.10 (M99): a critical wound makes no save roll and always inflicts damage; the other wounds are
                // saved as before. A profile without the ability keeps the arithmetic above.
                if (hw.devastating) {
                    q[g] = hw.hit * ((hw.wound - hw.critical_wound) *
                                         cache.unsaved(target.groups[g], batch.profile.armour_penetration) +
                                     hw.critical_wound);
                }
                // 24.23 (M100): a critical hit wounds without a roll; the other hits roll as before.
                if (lethal && !hw.devastating) {
                    q[g] = ((hw.hit - hw.critical_hit) * hw.wound + hw.critical_hit) *
                           cache.unsaved(target.groups[g], batch.profile.armour_penetration);
                }
                // M102 (D-104): with [DEVASTATING WOUNDS] too, the other hits can still be critical wounds.
                if (lethal && hw.devastating) {
                    const double u = cache.unsaved(target.groups[g], batch.profile.armour_penetration);
                    q[g] = (hw.hit - hw.critical_hit) * ((hw.wound - hw.critical_wound) * u + hw.critical_wound) +
                           hw.critical_hit * u;
                }
            }
            const double wounds_per_die =
                lethal ? (hw.hit - hw.critical_hit) * hw.wound + hw.critical_hit : hw.hit * hw.wound;
            out.attack_dice += batch.attack_dice;
            out.hits += batch.attack_dice * hw.hit;
            out.wounds += batch.attack_dice * wounds_per_die;
            out.unsaved += batch.attack_dice * q[target.slots[0].group];
            if (random_a) {
                out.attack_dice += extra_dice;
                out.hits += extra_dice * hw.hit;
                out.wounds += extra_dice * wounds_per_die;
                out.unsaved += extra_dice * q[target.slots[0].group];
            }
            run_dice([&]() {
                apply_one(dist, next, q);
                dist.swap(next);
            });
        }
    }

    // Read the outcome off the final distribution.
    std::vector<int> wounds_behind(slots + 1, 0);  // wounds of the slots after s
    for (std::size_t s = slots; s-- > 0;) {
        wounds_behind[s] = wounds_behind[s + 1] + (s + 1 < slots ? target.slots[s + 1].wounds_left : 0);
    }
    const auto front_fraction = [&](std::size_t s, std::size_t w) {
        if (s >= slots) return 0.0;
        const double wc = target.slots[s].wounds_char;
        return wc > 0 ? (wc - static_cast<double>(w)) / wc : 0.0;
    };
    const double initial_left = target.wounds_left();
    double remaining = 0.0;
    double equivalents = 0.0;
    for (std::size_t s = 0; s <= slots; ++s) {
        for (std::size_t w = 0; w < width; ++w) {
            const double p = dist[s * width + w];
            if (p == 0.0) continue;
            out.models_destroyed_pmf[s] += p;
            out.models_destroyed += p * static_cast<double>(s);
            remaining += p * (static_cast<double>(w) + (s < slots ? wounds_behind[s] : 0));
            equivalents += p * (static_cast<double>(s) + front_fraction(s, w));
        }
    }
    out.damage = initial_left - remaining;
    out.model_equivalents =
        equivalents - front_fraction(0, static_cast<std::size_t>(target.slots[0].wounds_left));
    return out;
}

// ---- the sampled outcome ----

SampledOutcome sample_outcome(std::span<const VolleyBatch> volley, const core::Unit& target, std::uint64_t seed,
                              int samples) {
    SampledOutcome out;
    out.samples = samples;
    // Only what the attack sequence reads: CHARACTER (05.03 groups), the models' characteristics and wounds.
    // Names, other keywords, abilities and weapons are dropped so each sample's copy is cheap.
    // M104 (D-106): 24.12 Feel No Pain is kept (resolve_attack_batch rolls it from the same dice). M107 (D-109): per part.
    core::Unit stripped = stripped_for_attacks(target, true);
    const int models_before = static_cast<int>(stripped.models.size());
    out.models_destroyed_pmf.assign(static_cast<std::size_t>(models_before) + 1, 0.0);

    // D-069: each batch's random A, rolled by resolve_attack_batch with the same dice.
    std::vector<std::vector<core::RandomAttackDice>> random(volley.size());
    for (std::size_t b = 0; b < volley.size(); ++b) {
        for (const core::DiceExpr& e : volley[b].random_attacks) random[b].push_back(core::RandomAttackDice{0, {}, e, 0});
    }
    core::DiceState dice_state{seed, 0};  // the bot's own dice (D-054)
    core::SeededDice dice(dice_state);
    const core::AllocationOrderChooser first_order =
        [](const core::Unit&, std::span<const core::AllocationGroup>,
           std::span<const std::vector<std::size_t>> legal) { return legal.front(); };
    const core::ModelChooser first_model = [](const core::Unit&, std::span<const core::ModelId> options) {
        return options.front();
    };
    // 24.38 (D-072): the attacker re-rolls every failed wound roll, as the bots do.
    const core::WoundRerollChooser all_failed = [](const core::WoundRolls& w) { return core::failed_wound_rolls(w); };
    OddsCache odds;  // M102 (D-104): for 24.23's choice
    double sum_d = 0.0;
    double sum_d2 = 0.0;
    double sum_m = 0.0;
    double sum_m2 = 0.0;
    for (int i = 0; i < samples; ++i) {
        core::Unit unit = stripped;
        int damage = 0;
        for (std::size_t b = 0; b < volley.size(); ++b) {
            const VolleyBatch& vb = volley[b];
            if (unit.models.empty()) break;  // the rest of the volley has nothing to attack
            const core::AttackBatch batch{unit.id, vb.profile, {}, vb.attack_dice, random[b]};
            // 24.23 (M102, D-104): with [DEVASTATING WOUNDS] too, the bot's choice (lethal_automatic_better).
            const core::AutomaticWoundChooser automatic = [&](const core::HitRolls& hits) {
                return lethal_automatic_better(odds, vb.profile, unit) ? hits.critical_hits() : 0;
            };
            const core::BatchResult r =
                core::resolve_attack_batch(dice, unit, batch, first_order, first_model, all_failed, automatic);
            for (const core::SaveStep& step : r.damage.steps) {
                if (step.damage) damage += step.damage->wounds_lost;
            }
            for (const core::DevastatingStep& step : r.devastating.steps) damage += step.damage.wounds_lost;  // 24.10
        }
        const int destroyed = models_before - static_cast<int>(unit.models.size());
        out.models_destroyed_pmf[static_cast<std::size_t>(destroyed)] += 1.0;
        sum_d += damage;
        sum_d2 += static_cast<double>(damage) * damage;
        sum_m += destroyed;
        sum_m2 += static_cast<double>(destroyed) * destroyed;
    }
    if (samples > 0) {
        const double n = samples;
        out.damage = sum_d / n;
        out.models_destroyed = sum_m / n;
        out.damage_sd = std::sqrt(std::max(0.0, sum_d2 / n - out.damage * out.damage));
        out.models_sd = std::sqrt(std::max(0.0, sum_m2 / n - out.models_destroyed * out.models_destroyed));
        for (double& p : out.models_destroyed_pmf) p /= n;
    }
    return out;
}

// ---- profiles ----

bool profile_supported(const core::WeaponProfile& profile) {
    // D-026 / D-071 ([TWIN-LINKED] is resolved, D-072). D-069: a random A or D is rolled; M102 (D-104): in melee too.
    return !core::unimplemented_ability_problem(profile);
}

bool profile_supported(const core::Weapon& weapon, const core::WeaponProfile& profile) {
    return profile_supported(profile) && !core::one_shot_problem(weapon, profile);  // 24.26 (M100, D-102)
}

double hazard_model_equivalents(const core::Unit& firer, int rolls, const core::GameState* records) {
    if (rolls <= 0 || firer.models.empty()) return 0.0;
    // 06.03: whether one roll fails and its mortal wounds (1, or 3 if every model is a MONSTER/VEHICLE), face by face.
    double p_fail = 0.0;
    int per_failure = 0;
    for (int face = 1; face <= kFaces; ++face) {
        core::ScriptedDice die{face};
        const core::HazardRolls h = core::make_hazard_rolls(die, firer, 1);
        if (h.failures > 0) {
            p_fail += 1.0 / kFaces;
            per_failure = h.mortal_wounds;
        }
    }
    if (!(p_fail > 0.0) || per_failure <= 0) return 0.0;
    // 06.02 reads CHARACTER and the models' wounds; the rest is dropped so the copies are cheap.
    core::Unit stripped = stripped_for_attacks(firer, false);  // M107 (D-109): CHARACTER per part
    const auto left = [](const core::Unit& u) {  // model equivalents left: a W-wound model at w wounds counts w / W
        double total = 0.0;
        for (const core::Model& m : u.models) {
            total += static_cast<double>(m.wounds_remaining) / static_cast<double>(std::max(1, m.characteristics.wounds));
        }
        return total;
    };
    const core::ModelChooser first = [](const core::Unit&, std::span<const core::ModelId> options) {
        return options.front();
    };
    const double before = left(stripped);
    double expected = 0.0;
    // M104 (D-106): with Feel No Pain (24.12) each mortal wound is lost with chance (X - 1) / 6.
    // M154 (D-156): with the records in play, the unit's against mortal wounds (every part's and the records' grants).
    const int fnp = (records != nullptr ? core::unit_feel_no_pain(*records, firer, core::WoundOrigin{true, false})
                                        : core::feel_no_pain(firer.abilities))
                        .value_or(0);
    const double fnp_lost = fnp > 0 ? (fnp - 1) / static_cast<double>(kFaces) : 1.0;
    for (int k = 1; k <= rolls; ++k) {  // k failed rolls: k x per_failure mortal wounds, inflicted together (06.03)
        const double pk = binomial(rolls, k, p_fail);
        if (pk == 0.0) continue;
        if (fnp <= 0) {
            core::Unit u = stripped;
            (void)core::inflict_mortal_wounds(u, k * per_failure, first);
            expected += pk * (before - left(u));
            continue;
        }
        for (int lost = 1; lost <= k * per_failure; ++lost) {
            const double pl = binomial(k * per_failure, lost, fnp_lost);
            if (pl == 0.0) continue;
            core::Unit u = stripped;
            (void)core::inflict_mortal_wounds(u, lost, first);
            expected += pk * pl * (before - left(u));
        }
    }
    return expected;
}

std::vector<double> capped_binomial(int n, double p, int cap) {
    const int top = std::max(0, std::min(n, cap));
    std::vector<double> out(static_cast<std::size_t>(top) + 1, 0.0);
    for (int k = 0; k <= n; ++k) out[static_cast<std::size_t>(std::min(k, top))] += binomial(n, k, p);
    return out;
}

double mortal_wound_model_equivalents(const core::Unit& unit, std::span<const double> pmf,
                                      const core::GameState* records) {
    if (unit.models.empty()) return 0.0;
    // 06.02 reads CHARACTER and the models' wounds; the rest is dropped so the copies are cheap (as for hazards).
    core::Unit stripped = stripped_for_attacks(unit, false);  // M107 (D-109): CHARACTER per part
    const auto left = [](const core::Unit& u) {  // model equivalents left: a W-wound model at w wounds counts w / W
        double total = 0.0;
        for (const core::Model& m : u.models) {
            total += static_cast<double>(m.wounds_remaining) / static_cast<double>(std::max(1, m.characteristics.wounds));
        }
        return total;
    };
    const core::ModelChooser first = [](const core::Unit&, std::span<const core::ModelId> options) {
        return options.front();
    };
    const double before = left(stripped);
    double expected = 0.0;
    // M104 (D-106): with Feel No Pain (24.12) k mortal wounds lose Binomial(k, (X - 1) / 6) wounds.
    const int fnp = (records != nullptr ? core::unit_feel_no_pain(*records, unit, core::WoundOrigin{true, false})  // M154
                                        : core::feel_no_pain(unit.abilities))
                        .value_or(0);
    std::vector<double> lost_pmf(pmf.begin(), pmf.end());
    if (fnp > 0) {
        const double p = (fnp - 1) / static_cast<double>(kFaces);
        std::fill(lost_pmf.begin(), lost_pmf.end(), 0.0);
        for (std::size_t k = 0; k < pmf.size(); ++k) {
            for (std::size_t j = 0; j <= k; ++j) {
                lost_pmf[j] += pmf[k] * binomial(static_cast<int>(k), static_cast<int>(j), p);
            }
        }
    }
    for (std::size_t k = 1; k < lost_pmf.size(); ++k) {
        if (!(lost_pmf[k] > 0.0)) continue;
        core::Unit u = stripped;
        (void)core::inflict_mortal_wounds(u, static_cast<int>(k), first);
        expected += lost_pmf[k] * (before - left(u));
    }
    return expected;
}

bool within_half_range(const core::WeaponProfile& profile, float gap_mm) {
    return profile.range_mm.has_value() && core::within(gap_mm, *profile.range_mm * 0.5f);  // 24.30, as core
}

bool within_range(const core::WeaponProfile& profile, float gap_mm) {
    return profile.range_mm.has_value() && core::within(gap_mm, *profile.range_mm);  // 04.02, D-009
}

// ---- from a game state ----

std::vector<core::AttackBatch> shooting_batches(const core::GameState& state, core::UnitId shooter,
                                                core::ShootingType type,
                                                std::span<const core::ShotDeclaration> shots, bool every_unit) {
    const core::Unit* unit = state.find_unit(shooter);
    if (unit == nullptr || !core::shot_problems(state, *unit, type, shots).empty()) return {};
    const auto selections = every_unit
                                ? core::make_weapon_selections(state, *unit, type, core::resolved_shots(state, *unit, shots))
                                : core::make_weapon_selections(state, *unit, type, shots);
    // M96 (D-097): the type's context (15.09 snap shooting: only a 6 hits, no [HEAVY]); the same for 10.04-10.06.
    return core::gather_attack_batches(state, selections, core::shooting_context(state, *unit, type));
}

std::vector<core::AttackBatch> melee_batches(const core::GameState& state, core::UnitId attacker,
                                             std::span<const core::MeleeDeclaration> declarations) {
    const core::Unit* unit = state.find_unit(attacker);
    if (unit == nullptr || !core::melee_problems(state, *unit, declarations).empty()) return {};
    const auto selections = core::make_melee_selections(state, declarations);
    return core::gather_attack_batches(state, selections, core::fighting_context(*unit));  // 24.21 (M99)
}

std::vector<TargetOutcome> evaluate_batches(OddsCache& cache, const core::GameState& state,
                                            std::span<const core::AttackBatch> batches) {
    std::vector<TargetOutcome> out;
    std::vector<core::UnitId> targets;
    for (const core::AttackBatch& b : batches) {
        if (std::find(targets.begin(), targets.end(), b.target) == targets.end()) targets.push_back(b.target);
    }
    for (const core::UnitId t : targets) {
        const core::Unit* unit = state.find_unit(t);
        if (unit == nullptr) continue;
        Volley v;
        for (const core::AttackBatch& b : batches) {
            if (b.target == t) v.push_back(volley_batch(b));
        }
        out.push_back(TargetOutcome{t, expected_outcome(cache, v, snapshot_of(*unit, cache.records()))});
    }
    return out;
}

double total_model_equivalents(std::span<const TargetOutcome> outcomes) {
    double total = 0.0;
    for (const TargetOutcome& o : outcomes) total += o.outcome.model_equivalents;
    return total;
}

std::vector<TargetOutcome> evaluate_shots(OddsCache& cache, const core::GameState& state, core::UnitId shooter,
                                          core::ShootingType type, std::span<const core::ShotDeclaration> shots) {
    const auto batches = shooting_batches(state, shooter, type, shots, cache.reads().warheads);
    return evaluate_batches(cache, state, batches);
}

std::vector<TargetOutcome> evaluate_melee(OddsCache& cache, const core::GameState& state, core::UnitId attacker,
                                          std::span<const core::MeleeDeclaration> declarations) {
    const auto batches = melee_batches(state, attacker, declarations);
    return evaluate_batches(cache, state, batches);
}

std::vector<TargetOutcome> evaluate_selections(OddsCache& cache, const core::GameState& state,
                                               std::span<const core::WeaponSelection> selections,
                                               const core::AttackContext& context) {
    const auto batches = core::gather_attack_batches(state, selections, context);
    if (cache.records() == nullptr) return evaluate_batches(cache, state, batches);
    const core::WeaponKind kind =
        context.type == core::AttackType::Fighting ? core::WeaponKind::Melee : core::WeaponKind::Ranged;
    struct Target {
        core::UnitId id;
        Volley volley;
        std::vector<core::AllocationGroup> groups;
        bool one_save = true;
    };
    std::vector<Target> targets;
    for (const core::AttackBatch& b : batches) {
        const core::Unit* unit = state.find_unit(b.target);
        if (unit == nullptr || unit->models.empty() || b.selections.empty()) continue;
        const core::WeaponSelection& first = selections[b.selections.front()];
        const core::Unit* attacker = core::find_unit_of_model(state, first.attacker);
        if (attacker == nullptr) continue;
        std::vector<core::AllocationGroup> groups =
            core::create_allocation_groups(state, *unit, core::save_against(state, attacker->id, first, b.profile, kind));
        const auto at = std::find_if(targets.begin(), targets.end(), [&](const Target& t) { return t.id == b.target; });
        if (at == targets.end()) {
            targets.push_back(Target{b.target, {volley_batch(b)}, std::move(groups)});
        } else {
            at->volley.push_back(volley_batch(b));
            at->one_save = at->one_save && at->groups == groups;
        }
    }
    std::vector<TargetOutcome> out;
    for (const Target& t : targets) {
        if (!t.one_save) continue;
        out.push_back(TargetOutcome{
            t.id, expected_outcome(cache, t.volley, snapshot_of(*state.find_unit(t.id), cache.records(), t.groups))});
    }
    return out;
}

std::vector<ShotOptionSet> shot_option_sets(const core::GameState& state, const core::Unit& shooter) {
    std::vector<ShotOptionSet> out;
    for (const core::ShootingType type : core::eligible_shooting_types(state, shooter)) {
        out.push_back(ShotOptionSet{type, core::shot_options(state, shooter, type)});
    }
    return out;
}

std::optional<ShootingPlan> best_shooting(OddsCache& cache, const core::GameState& state, core::UnitId shooter,
                                          core::UnitId target, double hazard_rate) {
    const core::Unit* unit = state.find_unit(shooter);
    const core::Unit* enemy = state.find_unit(target);
    if (unit == nullptr || enemy == nullptr || core::is_destroyed(*enemy)) return std::nullopt;
    return best_shooting(cache, state, shooter, target, hazard_rate, shot_option_sets(state, *unit));
}

std::optional<ShootingPlan> best_shooting(OddsCache& cache, const core::GameState& state, core::UnitId shooter,
                                          core::UnitId target, double hazard_rate, std::span<const ShotOptionSet> sets) {
    const core::Unit* unit = state.find_unit(shooter);
    const core::Unit* enemy = state.find_unit(target);
    if (unit == nullptr || enemy == nullptr || core::is_destroyed(*enemy)) return std::nullopt;
    const TargetSnapshot snap = snapshot_of(*enemy, cache.records());
    // D-077 (M68): [HAZARDOUS] priced at `hazard_rate` (0: not, as before M68), one hazard roll per weapon (24.15).
    std::optional<double> one_roll;
    const auto hazard_cost = [&](int rolls) {
        if (!(hazard_rate > 0.0) || rolls <= 0) return 0.0;
        if (rolls == 1) {
            if (!one_roll) one_roll = hazard_model_equivalents(*unit, 1, cache.records());
            return hazard_rate * *one_roll;
        }
        return hazard_rate * hazard_model_equivalents(*unit, rolls, cache.records());
    };
    std::optional<ShootingPlan> best;
    double best_value = 0.0;
    for (const ShotOptionSet& set : sets) {
        const core::ShootingType type = set.type;
        const std::vector<core::ShotDeclaration>& options = set.options;
        std::vector<core::ShotDeclaration> chosen;
        bool any_hazardous = false;
        for (const core::Model& model : unit->models) {
            std::vector<Candidate<core::ShotDeclaration>> cands;
            for (const core::ShotDeclaration& opt : options) {
                if (opt.model != model.id || opt.target != target) continue;
                const core::WeaponProfile& p = model.weapons[opt.weapon_index].profiles[opt.profile_index];
                // M211 (D-241): a [PLASMA WARHEAD] selects no target: it is priced apart (normal/target_marker.hpp).
                if (cache.reads().warheads && p.has<core::ability::PlasmaWarhead>()) continue;
                const core::ShotDeclaration one[] = {opt};
                const auto batches = shooting_batches(state, shooter, type, one);
                const Volley v = to_volley(batches);
                double value = expected_outcome(cache, v, snap).model_equivalents;
                if (p.has<core::ability::Hazardous>()) value -= hazard_cost(1);  // D-077: its own hazard roll
                cands.push_back({opt, value, is_close_quarters(p), opt.weapon_index});
            }
            // 24.07 applies outside close-quarters shooting, to non-MONSTER/VEHICLE models.
            const bool one_set = type != core::ShootingType::CloseQuarters && !core::is_monster_or_vehicle(*unit, model);
            for (const auto& d : pick_model_set(cands, one_set)) {
                any_hazardous = any_hazardous ||
                                model.weapons[d.weapon_index].profiles[d.profile_index].has<core::ability::Hazardous>();
                chosen.push_back(d);
            }
        }
        if (chosen.empty()) continue;
        const auto batches = shooting_batches(state, shooter, type, chosen);
        if (batches.empty()) continue;  // the combination broke a rule after all
        const Volley v = to_volley(batches);
        ShootingPlan plan{type, chosen, expected_outcome(cache, v, snap)};
        double value = plan.outcome.model_equivalents;
        if (any_hazardous && hazard_rate > 0.0) {  // D-077: the engine's count of hazard rolls (24.15)
            value -= hazard_cost(
                core::hazardous_weapons_selected(state, core::make_weapon_selections(state, *unit, type, chosen)));
        }
        if (!best || value > best_value) {
            best = std::move(plan);
            best_value = value;
        }
    }
    return best;
}

std::optional<MeleePlanValue> best_melee(OddsCache& cache, const core::GameState& state, core::UnitId attacker,
                                         core::UnitId target) {
    const core::Unit* unit = state.find_unit(attacker);
    const core::Unit* enemy = state.find_unit(target);
    if (unit == nullptr || enemy == nullptr || core::is_destroyed(*enemy)) return std::nullopt;
    const TargetSnapshot snap = snapshot_of(*enemy, cache.records());
    const auto options = core::melee_options(state, *unit);
    std::vector<core::MeleeDeclaration> chosen;
    for (const core::Model& model : unit->models) {
        const auto at_target = [&](const core::MeleeDeclaration& opt) {
            return opt.model == model.id && opt.targets.size() == 1 && opt.targets.front().unit == target;
        };
        const auto extra = [&](const core::MeleeDeclaration& opt) {
            return core::is_extra_attacks_weapon(model.weapons[opt.weapon_index]);
        };
        // 24.11 (D-071): [EXTRA ATTACKS] weapons are added below, unless the model has no other weapon to pick.
        const bool has_other =
            std::any_of(options.begin(), options.end(), [&](const auto& o) { return at_target(o) && !extra(o); });
        std::optional<Candidate<core::MeleeDeclaration>> best;
        for (const core::MeleeDeclaration& opt : options) {
            if (!at_target(opt) || (has_other && extra(opt))) continue;
            const core::MeleeDeclaration one[] = {opt};
            const Volley v = to_volley(melee_batches(state, attacker, one));
            const double value = expected_outcome(cache, v, snap).model_equivalents;
            if (!best || value > best->value) best = Candidate<core::MeleeDeclaration>{opt, value, false, 0};
        }
        if (!best) continue;
        chosen.push_back(best->decl);  // D-021: one melee weapon per model
        for (const core::MeleeDeclaration& opt : options) {  // 24.11: and each of its [EXTRA ATTACKS] weapons
            if (!at_target(opt) || !extra(opt) || opt.weapon_index == best->decl.weapon_index) continue;
            const bool taken = std::any_of(chosen.begin(), chosen.end(), [&](const core::MeleeDeclaration& d) {
                return d.model == opt.model && d.weapon_index == opt.weapon_index;
            });
            if (!taken) chosen.push_back(opt);
        }
    }
    if (chosen.empty()) return std::nullopt;
    const auto batches = melee_batches(state, attacker, chosen);
    if (batches.empty()) return std::nullopt;
    return MeleePlanValue{chosen, expected_outcome(cache, to_volley(batches), snap)};
}

// ---- PositionProbe ----

void PositionProbe::place(core::UnitId unit, std::span<const core::Position> positions) {
    core::Unit* u = scratch_.find_unit(unit);
    if (u == nullptr) throw std::logic_error("PositionProbe: unknown unit");
    for (std::size_t i = 0; i < u->models.size() && i < positions.size(); ++i) u->models[i].position = positions[i];
}

void PositionProbe::set_moved(core::UnitId unit, const core::UnitTurnFlags& flags) {
    core::Unit* u = scratch_.find_unit(unit);
    if (u == nullptr) throw std::logic_error("PositionProbe: unknown unit");
    u->turn_flags = flags;
    u->phase_flags.selected_to_shoot = false;
}

// ---- hypothetical ----

namespace {

// M154 (D-156): a hypothetical selection's profile and dice as the engine makes them with the records in play
// (select_weapon_target's 24.39 Damaged; selection_attack_values' records' effects; gather_attack_batches' A).
struct RecordsPick {
    core::AttackProfile profile;
    core::SelectionDice dice;
};

void record_damaged(core::WeaponSelection& sel, const core::Unit& attacker, const core::Model& model,
                    const core::WeaponAbilities& abilities) {
    // App 24.39 (D-119): a damaged model's attacks have -1 to hit; 24.29 [PSYCHIC] ignores it.
    if (!core::ignores_hit_penalties(abilities) && core::is_damaged(attacker, model)) {
        sel.hit_modifier -= 1;
        sel.hit_modifier_rules.push_back(core::HitModifierRule::Damaged);
    }
}

RecordsPick records_pick(const core::GameState& records, const core::Unit& attacker, const core::Model& model,
                         const core::WeaponProfile& p, core::WeaponSelection sel, const core::AttackContext& attack,
                         const core::Unit& target, bool attack_facts) {
    sel.attacker = model.id;
    if (attack_facts) {
        // M211 (D-241): with M203's facts of the attack (D-233, AT3), as select_weapon_target and gather_attack_batches
        // read them: a block that makes the target always within half range, then half range and cover, and the dice.
        if (!sel.target_within_half_range &&
            core::record_attack_effects(records, attacker, model, p, target).always_half_range) {
            sel.target_within_half_range = true;
        }
        const core::AttackFacts facts{sel.target_within_half_range, sel.benefit_of_cover};
        const core::RecordAttackEffects fx = core::record_attack_effects(records, attacker, model, p, target, &facts);
        return RecordsPick{core::to_attack_profile(core::attack_values(p, sel, attack, &target, &fx)),
                           core::record_selection_dice(records, attacker, model, p, sel, attack, target, fx)};
    }
    const core::RecordAttackEffects fx = core::record_attack_effects(records, attacker, model, p, target);
    RecordsPick out{core::to_attack_profile(core::attack_values(p, sel, attack, &target, &fx)), {}};
    if (const std::optional<core::DiceExpr> a = core::record_weapon_attacks(records, attacker, model, p)) {
        core::WeaponProfile modified = p;
        modified.attacks = *a;
        out.dice = core::selection_dice(modified, sel, attack);
    } else {
        out.dice = core::selection_dice(p, sel, attack);
    }
    return out;
}

}  // namespace

Volley unit_ranged_volley(OddsCache& cache, const core::Unit& attacker, const core::Unit& target,
                          const ShotContext& context) {
    Volley volley;
    const core::GameState* records = cache.records();  // M154 (D-156): null on the off path
    if (target.models.empty() || !context.visible) return volley;  // M89 (D-090): 13.09-13.11, not visible
    // M105 (D-107): 24.24 Lone Operative, through core's query: no enemy model more than X" from the unit can see it, or
    // target it with an [INDIRECT FIRE] weapon (the gap is the closest models', as core measures each observer's).
    if (const std::optional<float> lone = core::lone_operative_mm(target); lone && core::more_than(context.gap_mm, *lone)) {
        return volley;
    }
    // M105 (D-107): 24.33 Stealth: every ranged attack at the unit has the benefit of cover, terrain or not.
    // M154 (D-156): and a record's benefit of cover (13.08), with the records in play.
    const bool target_cover = context.target_cover || core::has_stealth(target) ||
                              (records != nullptr && core::record_cover(*records, target));
    // D-077 (M68): who is engaged (04.02, 10.06, 17.03). With the default context (an unengaged target, close-quarters
    // shooting at the unit engaged with) and no MONSTER/VEHICLE on either side nothing below changes the M67 volley.
    const EngagementFacts facts = facts_of(context, target);
    if (facts.target_engaged && !facts.with_target && !facts.target_mv) return volley;  // 04.02: engaged, not ours
    const TargetSnapshot snap = snapshot_of(target, records);
    core::AttackContext attack;
    attack.type = core::AttackType::Shooting;
    attack.heavy_conditions_met = context.heavy;
    std::optional<double> hazard;  // D-077: the attacker's expected loss to one hazard roll (24.15), when priced
    struct Pick {
        core::AttackProfile profile;
        int dice = 0;
        std::vector<core::DiceExpr> random;  // D-069: a random A, with its bonus dice in `dice`
    };
    for (const core::Model& model : attacker.models) {
        // Only read in close-quarters shooting (10.06), so only worked out there.
        const bool mv_model = facts.close_quarters && core::is_monster_or_vehicle(attacker, model);
        std::vector<Candidate<Pick>> cands;
        for (std::size_t w = 0; w < model.weapons.size(); ++w) {
            for (const core::WeaponProfile& p : model.weapons[w].profiles) {
                if (p.kind != core::WeaponKind::Ranged || !profile_supported(model.weapons[w], p)) continue;
                // M154 (D-156): with the records in play, the abilities they grant too (weapon_abilities(state, ...)).
                const core::WeaponAbilities abilities =
                    records != nullptr ? core::weapon_abilities(*records, attacker, model, p) : core::WeaponAbilities(p);
                if (records != nullptr ? !allowed_with(attacker, model, abilities, context.type)
                                       : !allowed_for_type(attacker, model, p, context.type)) {
                    continue;
                }
                if (!within_range(p, context.gap_mm)) continue;
                if (!target_allowed(facts, mv_model, p)) continue;  // D-077: 04.02, 10.06, 17.03
                core::WeaponSelection sel;
                sel.target = target.id;
                sel.target_within_half_range = within_half_range(p, context.gap_mm);       // 24.30
                sel.target_models_at_selection = static_cast<int>(target.models.size());  // 24.05
                // M145 (D-147): the selection the engine would record (the bot's hypothesis without records: never
                // damaged, D-147; M154, D-156: with them, the real 24.39), then the engine's own profile through the
                // modifier pipeline. M100 (D-102): a [PSYCHIC] weapon records no -1 and no cover (24.29), as the
                // engine's make_weapon_selections.
                if (!core::ignores_hit_penalties(abilities)) record_hit_rules(sel, facts, mv_model, p);  // D-077
                if (records != nullptr) record_damaged(sel, attacker, model, abilities);
                // M89 (D-090): 13.08 Benefit of Cover; not against an [IGNORES COVER] weapon (24.18, M90, D-091).
                sel.benefit_of_cover = target_cover && core::cover_can_apply(abilities);
                std::optional<RecordsPick> rp;
                if (records != nullptr) rp = records_pick(*records, attacker, model, p, sel, attack, target, cache.reads().attack_facts);
                const core::AttackProfile ap = rp ? rp->profile : core::selection_attack_profile(p, sel, attack, target);
                const core::SelectionDice sd = rp ? rp->dice : core::selection_dice(p, sel, attack);
                std::vector<core::DiceExpr> random;
                int dice = sd.dice + sd.bonus;
                if (sd.random) {  // D-069; M102 (D-104): a fixed A rolled only for its random [RAPID FIRE] X is known
                    if (sd.random->is_fixed()) {
                        dice += sd.random->modifier;
                    } else {
                        random.push_back(*sd.random);
                    }
                }
                if (sd.rapid_fire) random.push_back(*sd.rapid_fire);  // M102 (D-104)
                const VolleyBatch one[] = {VolleyBatch{ap, dice, random}};
                double value = expected_outcome(cache, one, snap).model_equivalents;
                if (context.hazard_rate > 0.0 && p.has<core::ability::Hazardous>()) {
                    if (!hazard) hazard = hazard_model_equivalents(attacker, 1, records);
                    value -= context.hazard_rate * *hazard;  // D-077: its hazard roll, in the target's model equivalents
                }
                cands.push_back({Pick{ap, dice, random}, value,
                                 records != nullptr ? abilities.has<core::ability::CloseQuarters>() : is_close_quarters(p), w});
            }
        }
        const bool one_set =
            context.type != core::ShootingType::CloseQuarters && !core::is_monster_or_vehicle(attacker, model);
        for (const Pick& pick : pick_model_set(cands, one_set)) add_to_volley(volley, pick.profile, pick.dice, pick.random);
    }
    return volley;
}

Volley unit_melee_volley(OddsCache& cache, const core::Unit& attacker, const core::Unit& target, double hazard_rate) {
    Volley volley;
    if (target.models.empty()) return volley;
    const core::GameState* records = cache.records();  // M154 (D-156): null on the off path
    const TargetSnapshot snap = snapshot_of(target, records);
    core::AttackContext attack;
    attack.type = core::AttackType::Fighting;
    // M100 (D-102): a [ONE SHOT] profile of a spent weapon is not usable (24.26).
    const auto usable_of = [](const core::Weapon& w) {
        return [&w](const core::WeaponProfile& p) {
            return p.kind == core::WeaponKind::Melee && profile_supported(w, p);
        };
    };
    std::optional<double> hazard;  // D-077: the attacker's expected loss to one hazard roll (24.15), when priced
    for (const core::Model& model : attacker.models) {
        // 24.11 (D-071): the best of the model's other melee weapons, plus every [EXTRA ATTACKS] weapon; a model
        // with no other weapon it can use picks among its [EXTRA ATTACKS] weapons too.
        const bool has_other = std::any_of(model.weapons.begin(), model.weapons.end(), [&](const core::Weapon& w) {
            return !core::is_extra_attacks_weapon(w) && std::any_of(w.profiles.begin(), w.profiles.end(), usable_of(w));
        });
        std::optional<VolleyBatch> best;
        std::size_t best_weapon = 0;
        double best_value = 0.0;
        for (std::size_t wi = 0; wi < model.weapons.size(); ++wi) {
            const core::Weapon& weapon = model.weapons[wi];
            if (has_other && core::is_extra_attacks_weapon(weapon)) continue;
            for (const core::WeaponProfile& p : weapon.profiles) {
                if (!usable_of(weapon)(p)) continue;
                core::WeaponSelection sel;
                sel.target = target.id;
                // M145 (D-147): the engine's own profile (24.03 [ANTI] against the target's keywords). M154 (D-156):
                // with the records in play, the real 24.39 Damaged and the records' effects and A.
                std::optional<RecordsPick> rp;
                if (records != nullptr) {
                    record_damaged(sel, attacker, model, core::weapon_abilities(*records, attacker, model, p));
                    rp = records_pick(*records, attacker, model, p, sel, attack, target, cache.reads().attack_facts);
                }
                const core::AttackProfile ap = rp ? rp->profile : core::selection_attack_profile(p, sel, attack, target);
                // M102 (D-104): a random A (rolled before Select Targets in a fight) counts as its expression here.
                const core::SelectionDice sd = rp ? rp->dice : core::selection_dice(p, sel, attack);
                std::vector<core::DiceExpr> random;
                if (sd.random) random.push_back(*sd.random);
                const VolleyBatch one{ap, sd.dice + sd.bonus, random};
                double value = expected_outcome(cache, std::span<const VolleyBatch>(&one, 1), snap).model_equivalents;
                if (hazard_rate > 0.0 && p.has<core::ability::Hazardous>()) {
                    if (!hazard) hazard = hazard_model_equivalents(attacker, 1, records);
                    value -= hazard_rate * *hazard;  // D-077: its hazard roll, in the target's model equivalents
                }
                if (!best || value > best_value) {
                    best = one;
                    best_weapon = wi;
                    best_value = value;
                }
            }
        }
        if (!best) continue;
        add_to_volley(volley, best->profile, best->attack_dice, best->random_attacks);  // D-021: one melee weapon per model
        for (std::size_t wi = 0; wi < model.weapons.size(); ++wi) {
            const core::Weapon& weapon = model.weapons[wi];
            if (wi == best_weapon || !core::is_extra_attacks_weapon(weapon)) continue;
            for (const core::WeaponProfile& p : weapon.profiles) {  // its first usable profile (D-001)
                if (!usable_of(weapon)(p)) continue;
                core::WeaponSelection sel;
                sel.target = target.id;
                std::optional<RecordsPick> rp;  // M154 (D-156)
                if (records != nullptr) {
                    record_damaged(sel, attacker, model, core::weapon_abilities(*records, attacker, model, p));
                    rp = records_pick(*records, attacker, model, p, sel, attack, target, cache.reads().attack_facts);
                }
                const core::AttackProfile ap = rp ? rp->profile : core::selection_attack_profile(p, sel, attack, target);  // D-147
                const core::SelectionDice sd = rp ? rp->dice : core::selection_dice(p, sel, attack);  // M102 (D-104): a random A too
                std::vector<core::DiceExpr> random;
                if (sd.random) random.push_back(*sd.random);
                add_to_volley(volley, ap, sd.dice + sd.bonus, random);
                break;
            }
        }
    }
    return volley;
}

}  // namespace wh40k::ai::analysis
