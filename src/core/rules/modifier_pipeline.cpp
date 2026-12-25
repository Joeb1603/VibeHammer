#include "core/rules/modifier_pipeline.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "core/geometry/units.hpp"

namespace wh40k::core {

namespace {

// 02.02.01: the step a modifier is applied in (1 set, 2 multiply, 3 add, 4 divide, 5 subtract).
int step_of(ModifierOp op) {
    switch (op) {
        case ModifierOp::Set: return 1;
        case ModifierOp::Multiply: return 2;
        case ModifierOp::Add: return 3;
        case ModifierOp::Divide: return 4;
        case ModifierOp::Subtract: return 5;
    }
    return 3;
}

// 02.02.01: WS, BS, Sv, InSv and Ld improve by lowering the number; AP improves by lowering it (more negative).
bool lower_is_better(ModifiedValue v) {
    return v == ModifiedValue::Skill || v == ModifiedValue::Save || v == ModifiedValue::InvulnSave ||
           v == ModifiedValue::Leadership || v == ModifiedValue::ArmourPenetration ||
           v == ModifiedValue::StratagemCost;
}

int fixed_amount(const Modifier& m) {
    if (!m.amount.is_fixed()) {
        throw std::logic_error("02.02.01 (D-147): a random amount (" + to_string(m.amount) +
                               ") can only modify a random characteristic");
    }
    return m.amount.fixed_value();
}

// One modifier applied to a number (the steps' arithmetic, fractions kept), its own bound respected.
double apply_one(double value, const Modifier& m, bool& bounded) {
    const double a = static_cast<double>(fixed_amount(m));
    double out = value;
    switch (m.op) {
        case ModifierOp::Set: out = a; break;
        case ModifierOp::Multiply: out = value * a; break;
        case ModifierOp::Add: out = value + a; break;
        case ModifierOp::Divide:
            if (a == 0.0) throw std::logic_error("02.02.01: a division modifier by 0");
            out = value / a;
            break;
        case ModifierOp::Subtract: out = value - a; break;
    }
    if (m.bound) {
        const double b = static_cast<double>(*m.bound);
        const double was = out;
        if (out < value) out = std::max(out, std::min(value, b));
        if (out > value) out = std::min(out, std::max(value, b));
        bounded = bounded || out != was;
    }
    return out;
}

// The modifiers that are applied: 02.02.02's ignored ones, those another replaces ("instead of") and the losers of a
// non-cumulative group go to `ignored`.
std::vector<Modifier> select_modifiers(ModifiedValue v, int base, std::span<const Modifier> modifiers,
                                       const IgnoreModifiers& ignore, std::vector<Modifier>& ignored) {
    std::vector<CoreSource> replaced;
    for (const Modifier& m : modifiers) {
        if (m.instead_of) replaced.push_back(*m.instead_of);
    }
    std::vector<Modifier> kept;
    for (const Modifier& m : modifiers) {
        const bool is_replaced =
            m.source.core && std::find(replaced.begin(), replaced.end(), *m.source.core) != replaced.end();
        if (is_replaced || (ignore.detrimental && !improves(v, m) && m.op != ModifierOp::Set)) {
            ignored.push_back(m);
        } else if (ignore.detrimental && m.op == ModifierOp::Set && m.amount.is_fixed() &&
                   ((lower_is_better(v) && m.amount.fixed_value() > base) ||
                    (!lower_is_better(v) && m.amount.fixed_value() < base))) {
            ignored.push_back(m);
        } else {
            kept.push_back(m);
        }
    }
    // "Not cumulative": in each group, the one that improves the value most (alone, from the base).
    std::vector<Modifier> out;
    for (std::size_t i = 0; i < kept.size(); ++i) {
        const Modifier& m = kept[i];
        if (m.not_cumulative == 0) {
            out.push_back(m);
            continue;
        }
        std::size_t best = i;
        for (std::size_t j = 0; j < kept.size(); ++j) {
            if (kept[j].not_cumulative != m.not_cumulative || j == best) continue;
            bool unused = false;
            const double vb = apply_one(base, kept[best], unused);
            const double vj = apply_one(base, kept[j], unused);
            const bool better = lower_is_better(v) ? vj < vb : vj > vb;
            if (better || (vj == vb && j < best)) best = j;
        }
        if (best == i) {
            out.push_back(m);
        } else {
            ignored.push_back(m);
        }
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const Modifier& a, const Modifier& b) { return step_of(a.op) < step_of(b.op); });
    return out;
}

}  // namespace

std::string to_string(ModifiedValue v) {
    switch (v) {
        case ModifiedValue::Move: return "M";
        case ModifiedValue::Toughness: return "T";
        case ModifiedValue::Save: return "Sv";
        case ModifiedValue::InvulnSave: return "InSv";
        case ModifiedValue::Wounds: return "W";
        case ModifiedValue::Leadership: return "Ld";
        case ModifiedValue::ObjectiveControl: return "OC";
        case ModifiedValue::Range: return "Range";
        case ModifiedValue::Attacks: return "A";
        case ModifiedValue::Skill: return "BS/WS";
        case ModifiedValue::Strength: return "S";
        case ModifiedValue::ArmourPenetration: return "AP";
        case ModifiedValue::Damage: return "D";
        case ModifiedValue::HitRoll: return "hit roll";
        case ModifiedValue::WoundRoll: return "wound roll";
        case ModifiedValue::SaveRoll: return "saving throw";
        case ModifiedValue::AdvanceRoll: return "advance roll";
        case ModifiedValue::ChargeRoll: return "charge roll";
        case ModifiedValue::BattleShockRoll: return "battle-shock roll";
        case ModifiedValue::HazardRoll: return "hazard roll";
        case ModifiedValue::FeelNoPainRoll: return "Feel No Pain roll";
        case ModifiedValue::DeadlyDemiseRoll: return "Deadly Demise roll";
        case ModifiedValue::MobileRoll: return "Mobile roll";
        case ModifiedValue::SurgeRoll: return "surge roll";
        case ModifiedValue::ChargeDistance: return "charge distance";
        case ModifiedValue::DetectionRange: return "detection range";
        case ModifiedValue::LoneOperative: return "Lone Operative";
        case ModifiedValue::StratagemCost: return "CP cost";
        case ModifiedValue::AuraRange: return "aura range";
    }
    return "value";
}

bool is_roll(ModifiedValue v) noexcept {
    return v >= ModifiedValue::HitRoll && v <= ModifiedValue::SurgeRoll;
}

std::string rule_number(CoreSource s) {
    switch (s) {
        case CoreSource::Heavy: return "24.16";
        case CoreSource::Lance: return "24.21";
        case CoreSource::Melta: return "24.25";
        case CoreSource::RapidFire: return "24.30";
        case CoreSource::Blast: return "24.05";
        case CoreSource::Cleave: return "24.06";
        case CoreSource::BenefitOfCover: return "13.08";
        case CoreSource::CloseQuartersShooting: return "10.06";
        case CoreSource::EngagedMonsterTarget: return "17.03";
        case CoreSource::Damaged: return "24.39";
        case CoreSource::Anti: return "24.03";
        case CoreSource::IndirectShooting: return "10.07";
        case CoreSource::SnapShooting: return "15.09";
        case CoreSource::EpicChallenge: return "15.03";
        case CoreSource::ArmourPenetration: return "05.03";
        case CoreSource::IntoTheFray: return "15.11";
        case CoreSource::TakeToTheSkies: return "21.03";
        case CoreSource::BattleShocked: return "01.07";
        case CoreSource::PlungingFire: return "22.05";
        case CoreSource::TestOnly: return "test";
        case CoreSource::Fortification: return "D-175";
    }
    return "";
}

std::string to_string(CoreSource s) {
    switch (s) {
        case CoreSource::Heavy: return "[HEAVY]";
        case CoreSource::Lance: return "[LANCE]";
        case CoreSource::Melta: return "[MELTA]";
        case CoreSource::RapidFire: return "[RAPID FIRE]";
        case CoreSource::Blast: return "[BLAST]";
        case CoreSource::Cleave: return "[CLEAVE]";
        case CoreSource::BenefitOfCover: return "Benefit of Cover";
        case CoreSource::CloseQuartersShooting: return "Close-quarters Shooting";
        case CoreSource::EngagedMonsterTarget: return "an engaged MONSTER or VEHICLE target";
        case CoreSource::Damaged: return "Damaged";
        case CoreSource::Anti: return "[ANTI]";
        case CoreSource::IndirectShooting: return "Indirect Shooting";
        case CoreSource::SnapShooting: return "Snap Shooting";
        case CoreSource::EpicChallenge: return "Epic Challenge";
        case CoreSource::ArmourPenetration: return "AP";
        case CoreSource::IntoTheFray: return "Into the Fray";
        case CoreSource::TakeToTheSkies: return "taking to the skies";
        case CoreSource::BattleShocked: return "battle-shocked";
        case CoreSource::PlungingFire: return "Plunging Fire";
        case CoreSource::TestOnly: return "test source";
        case CoreSource::Fortification: return "Fortification";
    }
    return "";
}

Modifier core_modifier(ModifierOp op, int amount, CoreSource source) {
    Modifier m;
    m.op = op;
    m.amount = DiceExpr::fixed(amount);
    m.source.core = source;
    return m;
}

Modifier improve(ModifiedValue v, int by, ModifierSource source) {
    Modifier m;
    m.op = lower_is_better(v) ? ModifierOp::Subtract : ModifierOp::Add;
    m.amount = DiceExpr::fixed(by);
    m.source = source;
    return m;
}

Modifier worsen(ModifiedValue v, int by, ModifierSource source) {
    Modifier m;
    m.op = lower_is_better(v) ? ModifierOp::Add : ModifierOp::Subtract;
    m.amount = DiceExpr::fixed(by);
    m.source = source;
    return m;
}

bool improves(ModifiedValue v, const Modifier& m) {
    // A random amount is a positive number of dice: its sign is the op's.
    const int a = m.amount.is_fixed() ? m.amount.fixed_value() : 1;
    bool raises = false;
    switch (m.op) {
        case ModifierOp::Add: raises = a > 0; break;
        case ModifierOp::Subtract: raises = a < 0; break;
        case ModifierOp::Multiply: raises = a > 1; break;
        case ModifierOp::Divide: raises = a < 1; break;
        case ModifierOp::Set: return true;  // judged against the base by apply_modifiers
    }
    return lower_is_better(v) ? !raises : raises;
}

ValueLimits value_limits(ModifiedValue v) {
    switch (v) {
        case ModifiedValue::Move: return {1, std::nullopt};      // inches
        case ModifiedValue::Toughness: return {1, std::nullopt};
        case ModifiedValue::Save: return {2, std::nullopt};      // "cannot be 1+ or better"
        case ModifiedValue::InvulnSave: return {2, std::nullopt};
        case ModifiedValue::Leadership: return {5, 8};           // "cannot be 4+ (or better) or 9+ (or worse)"
        case ModifiedValue::ObjectiveControl: return {0, std::nullopt};
        case ModifiedValue::Range: return {1, std::nullopt};     // inches
        case ModifiedValue::Attacks: return {1, std::nullopt};
        case ModifiedValue::Skill: return {2, 6};                // "cannot be 1+ (or better) or 7+ (or worse)"
        case ModifiedValue::Strength: return {1, std::nullopt};
        case ModifiedValue::ArmourPenetration: return {std::nullopt, 0};  // "cannot be worse than 0"
        case ModifiedValue::Damage: return {1, std::nullopt};
        case ModifiedValue::ChargeRoll: return {1, 12};          // "cannot be greater than 12"
        case ModifiedValue::ChargeDistance: return {0, std::nullopt};  // 21.03 (as M113, D-115): never below 0
        case ModifiedValue::DetectionRange: return {9, 30};      // "cannot be better than 9" or worse than 30""
        case ModifiedValue::LoneOperative: return {9, 30};
        case ModifiedValue::StratagemCost: return {0, std::nullopt};  // "or reduced to below 0" (+1 at most: below)
        case ModifiedValue::AuraRange: return {0, std::nullopt};
        default: return {1, std::nullopt};                       // a dice roll: "less than 1 is changed to 1"
    }
}

Modified apply_modifiers(ModifiedValue v, int base, std::span<const Modifier> modifiers,
                         const IgnoreModifiers& ignore) {
    Modified out;
    out.base = base;
    out.value = base;
    out.applied = select_modifiers(v, base, modifiers, ignore, out.ignored);
    double value = base;
    bool bounded = false;
    for (const Modifier& m : out.applied) {
        value = apply_one(value, m, bounded);
        // 02.02.01 step 1: "rules that modify a characteristic in this step to a new value of '0' ... cannot be
        // modified by other rules (skip steps 2-5)". D-147 (own decision): such a value is final, the limits don't
        // raise it either.
        if (m.op == ModifierOp::Set && value == 0.0) {
            out.value = 0;
            for (std::size_t i = 1; i < out.applied.size(); ++i) {
                if (step_of(out.applied[i].op) > 1) out.ignored.push_back(out.applied[i]);
            }
            out.applied.erase(std::remove_if(out.applied.begin(), out.applied.end(),
                                             [](const Modifier& x) { return step_of(x.op) > 1; }),
                              out.applied.end());
            return out;
        }
    }
    int result = static_cast<int>(std::ceil(value));  // step 6: round fractions up
    out.limited = bounded;
    const bool always_bounded = v == ModifiedValue::DetectionRange || v == ModifiedValue::LoneOperative;
    if (!out.applied.empty() || always_bounded) {
        const ValueLimits lim = value_limits(v);
        int limited = result;
        if (lim.min) limited = std::max(limited, *lim.min);
        if (lim.max) limited = std::min(limited, *lim.max);
        // 02.02.01: "A stratagem cannot have its CP increased by more than 1".
        if (v == ModifiedValue::StratagemCost) limited = std::min(limited, base + 1);
        out.limited = out.limited || limited != result;
        result = limited;
    }
    out.value = result;
    return out;
}

Modified unmodifiable(ModifiedValue) {
    Modified out;
    out.none = true;
    return out;
}

ModifiedDistance apply_distance_modifiers(ModifiedValue v, float base_mm, std::span<const Modifier> modifiers,
                                          const IgnoreModifiers& ignore) {
    ModifiedDistance out;
    out.base_mm = base_mm;
    out.value_mm = base_mm;
    const int base_in = static_cast<int>(std::lround(base_mm / MM_PER_INCH));
    out.applied = select_modifiers(v, base_in, modifiers, ignore, out.ignored);
    if (out.applied.empty()) return out;  // bit for bit the characteristic
    double inches = static_cast<double>(base_mm) / static_cast<double>(MM_PER_INCH);
    bool bounded = false;
    bool fractions = false;
    for (const Modifier& m : out.applied) {
        inches = apply_one(inches, m, bounded);
        fractions = fractions || m.op == ModifierOp::Multiply || m.op == ModifierOp::Divide;
    }
    if (fractions) inches = std::ceil(inches - 1e-9);  // step 6: round up (a fraction from multiplying or dividing)
    const ValueLimits lim = value_limits(v);
    double limited = inches;
    if (lim.min) limited = std::max(limited, static_cast<double>(*lim.min));
    if (lim.max) limited = std::min(limited, static_cast<double>(*lim.max));
    out.limited = bounded || limited != inches;
    out.value_mm = static_cast<float>(limited * static_cast<double>(MM_PER_INCH));
    return out;
}

ModifiedDice apply_dice_modifiers(ModifiedValue v, const DiceExpr& base, std::span<const Modifier> modifiers,
                                  const IgnoreModifiers& ignore) {
    ModifiedDice out;
    out.base = base;
    out.value = base;
    out.applied = select_modifiers(v, base.is_fixed() ? base.fixed_value() : base.min_value(), modifiers, ignore,
                                   out.ignored);
    for (const Modifier& m : out.applied) {
        switch (m.op) {
            case ModifierOp::Set: out.value = m.amount; break;
            case ModifierOp::Add:
                if (m.bound && out.value.is_fixed() && m.amount.is_fixed()) {
                    // M181 (D-198, F4): an addition's own maximum ("to a maximum Damage characteristic of 6"); a value
                    // already above it is not lowered.
                    const int was = out.value.fixed_value();
                    const int added = was + m.amount.fixed_value();
                    out.value = DiceExpr::fixed(added > *m.bound ? std::max(was, *m.bound) : added);
                } else if (m.bound && m.amount.is_fixed() && out.value.max_value() + m.amount.fixed_value() <= *m.bound) {
                    // A random value that can't pass the maximum (D3 + 2 to a maximum of 6): the addition alone.
                    out.value.modifier = static_cast<std::int16_t>(out.value.modifier + m.amount.fixed_value());
                } else if (m.bound) {
                    // One that could would bound its roll, which a DiceExpr can't say (as multiplying one: D-148).
                    throw std::logic_error("02.02.01 (D-198): a bounded addition that a random " + to_string(v) +
                                           " could pass is not supported");
                } else if (m.amount.is_fixed()) {
                    out.value.modifier = static_cast<std::int16_t>(out.value.modifier + m.amount.fixed_value());
                } else {
                    out.extra_dice.push_back(m.amount);
                }
                break;
            case ModifierOp::Subtract:
                out.value.modifier = static_cast<std::int16_t>(out.value.modifier - fixed_amount(m));
                break;
            case ModifierOp::Divide:
                if (!out.value.is_fixed()) {
                    // M161 (D-167, G5, own decision): a random value is divided once rolled (DiceExpr::divide; two
                    // divisions multiply); its subtractions are then made before the division, not after.
                    const int by = fixed_amount(m) * std::max(1, static_cast<int>(out.value.divide));
                    if (by < 2 || by > 255) throw std::logic_error("02.02.01: a random value's division by " + std::to_string(by));
                    out.value.divide = static_cast<std::uint8_t>(by);
                    break;
                }
                [[fallthrough]];
            case ModifierOp::Multiply:
                if (!out.value.is_fixed()) {
                    throw std::logic_error("02.02.01 (D-147): multiplying or dividing a random " + to_string(v) +
                                           " is not supported");
                }
                {
                    bool unused = false;
                    out.value = DiceExpr::fixed(static_cast<int>(
                        std::ceil(apply_one(out.value.fixed_value(), m, unused))));
                }
                break;
        }
    }
    return out;
}

int limited_dice_result(ModifiedValue v, int rolled, bool modified) {
    if (!modified) return rolled;
    const ValueLimits lim = value_limits(v);
    if (lim.min) rolled = std::max(rolled, *lim.min);
    if (lim.max) rolled = std::min(rolled, *lim.max);
    return rolled;
}

int RollModifiers::applied_net(ModifiedValue roll) const {
    return roll == ModifiedValue::HitRoll || roll == ModifiedValue::WoundRoll ? cap_hit_wound_modifier(net) : net;
}

RollModifiers roll_modifiers(ModifiedValue roll, std::span<const Modifier> modifiers, const IgnoreModifiers& ignore) {
    RollModifiers out;
    out.applied = select_modifiers(roll, 0, modifiers, ignore, out.ignored);
    for (const Modifier& m : out.applied) {
        switch (m.op) {
            case ModifierOp::Add: out.net += fixed_amount(m); break;
            case ModifierOp::Subtract: out.net -= fixed_amount(m); break;
            default:
                throw std::logic_error("02.02.01 (D-147): a roll is modified by adding or subtracting (a die set to a "
                                       "value is a roll change, 01.05.08)");
        }
    }
    return out;
}

int modified_roll(ModifiedValue roll, int unmodified, int net_modifier, std::optional<int> at_most) {
    const int net = roll == ModifiedValue::HitRoll || roll == ModifiedValue::WoundRoll
                        ? cap_hit_wound_modifier(net_modifier)
                        : net_modifier;
    int r = modified_result(unmodified, net);
    if (roll == ModifiedValue::ChargeRoll) r = std::min(r, 12);  // 02.02.01
    if (at_most) r = std::min(r, *at_most);
    return r;
}

}  // namespace wh40k::core
