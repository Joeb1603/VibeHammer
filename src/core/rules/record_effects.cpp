#include "core/rules/record_effects.hpp"

#include <algorithm>

#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/model/attached.hpp"
#include "core/model/keywords.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

namespace {

const ArmyRulesState* rules_of(const GameState& s) noexcept {
    return s.army_rules && !s.army_rules->attachments.empty() ? &*s.army_rules : nullptr;
}

bool contains(const std::vector<ModelId>& ids, ModelId id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

bool unit_matches(const RecordUnitFilter& f, Side side, const Unit& unit) {
    if (f.friendly && (unit.side == side) != *f.friendly) return false;
    for (const std::string& k : f.keywords) {
        if (!has_keyword(unit, k)) return false;
    }
    for (const std::string& k : f.not_keywords) {
        if (has_keyword(unit, k)) return false;
    }
    return true;
}

bool model_matches(const RecordUnitFilter& f, const Unit& unit, const Model& m) {
    for (const std::string& k : f.keywords) {
        if (!model_has_keyword(unit, m, k)) return false;
    }
    for (const std::string& k : f.not_keywords) {
        if (model_has_keyword(unit, m, k)) return false;
    }
    return true;
}

bool attack_matches(const RecordAttackFilter& f, const WeaponProfile& profile, const Unit& target) {
    if (f.type && *f.type != profile.kind) return false;
    return unit_matches(f.target, target.side, target);
}

// 19.04: a CHARACTER model is leading the unit (its leader part has a model left).
bool led(const Unit& unit) {
    const AttachedUnit* leader = attached_part(unit, AttachedRole::Leader);
    return leader != nullptr && models_left(unit, *leader) > 0;
}

bool is_leader_model(const Unit& unit, ModelId id) {
    const AttachedUnit* part = attached_part_of(unit, id);
    return part != nullptr && part->role == AttachedRole::Leader;
}

bool any_source_in(const Unit& unit, const RecordAttachment& a) {
    if (a.models.empty()) return true;
    return std::any_of(unit.models.begin(), unit.models.end(), [&a](const Model& m) { return contains(a.models, m.id); });
}

// A non-aura effect of attachment `a` for `unit` (and `model`; nullptr: the unit as a whole).
bool own_effect_holds(const RecordEffect& e, const RecordAttachment& a, const Unit& unit, const Model* model) {
    if (!a.unit) {  // the army's: every unit of its side
        if (unit.side != a.side) return false;
    } else if (*a.unit != unit.id || !any_source_in(unit, a)) {
        return false;
    }
    if (e.when == RecordWhen::Led && !led(unit)) return false;
    switch (e.who) {
        case RecordWho::Unit: return true;
        case RecordWho::Models: return model != nullptr && contains(a.models, model->id);
        case RecordWho::Leaders: return model != nullptr && is_leader_model(unit, model->id);
    }
    return false;
}

// The unit holding attachment `a`'s models on the battlefield (`known` when it is that unit).
const Unit* battlefield_holder(const GameState& s, const RecordAttachment& a, const Unit& known, bool known_on_field) {
    if (!a.unit) return nullptr;
    if (*a.unit == known.id) return known_on_field ? &known : nullptr;
    return s.find_unit(*a.unit);
}

// The modifiers another record's effect makes to `rule`'s aura range from model `m` of `su` (Synaptic Linchpin).
void range_modifiers(const ArmyRulesState& ar, const std::string& rule, Side side, const Unit& su, const Model& m,
                     std::vector<Modifier>& out) {
    for (const RecordAttachment& a : ar.attachments) {
        if (a.side != side || !a.unit || *a.unit != su.id || !contains(a.models, m.id)) continue;
        for (const RecordEffect& e : ar.records[a.record].effects) {
            for (const RecordBlock& b : e.blocks) {
                const auto* mod = std::get_if<RecordModify>(&b);
                if (mod == nullptr || mod->value != ModifiedValue::AuraRange || mod->rule != rule) continue;
                Modifier x = mod->modifier;
                x.source.record = a.record;
                out.push_back(x);
            }
        }
    }
}

bool source_reaches(const ArmyRulesState& ar, const RuleRecord& r, Side side, const RecordAura& aura, const Unit& su,
                    const Model& m, const Unit& unit) {
    std::vector<Modifier> mods;
    range_modifiers(ar, r.key.name, side, su, m, mods);
    const float base = inches_to_mm(static_cast<float>(aura.range_in));
    const float range = mods.empty() ? base : apply_distance_modifiers(ModifiedValue::AuraRange, base, mods).value_mm;
    const std::optional<float> d = model_distance_to_unit(pose_of(m), unit);
    return d && within(*d, range);
}

// 22.01: `unit` is within range of the aura of record `ri` (side `side`).
bool aura_holds(const GameState& s, const ArmyRulesState& ar, std::uint32_t ri, Side side, const RecordAura& aura,
                const Unit& unit) {
    if (!unit_matches(aura.units, side, unit)) return false;
    const bool on_field = s.find_unit(unit.id) != nullptr;
    if (!on_field) return false;
    const RuleRecord& r = ar.records[ri];
    for (const RecordAttachment& a : ar.attachments) {
        if (a.record != ri || a.side != side) continue;
        const Unit* su = battlefield_holder(s, a, unit, on_field);
        if (su == nullptr) continue;
        for (const Model& m : su->models) {
            if (!a.models.empty() && !contains(a.models, m.id)) continue;
            if (aura.from && !model_matches(*aura.from, *su, m)) continue;
            if (source_reaches(ar, r, side, aura, *su, m, unit)) return true;
        }
    }
    // D-148 (own decision): a model another record gives this rule's range (Synaptic Linchpin's "within 9" of the
    // bearer, that unit is within Synapse Range") is a source of it too.
    for (const RecordAttachment& a : ar.attachments) {
        if (a.side != side || a.record == ri || !a.unit) continue;
        bool gives = false;
        for (const RecordEffect& e : ar.records[a.record].effects) {
            for (const RecordBlock& b : e.blocks) {
                const auto* mod = std::get_if<RecordModify>(&b);
                gives = gives || (mod != nullptr && mod->value == ModifiedValue::AuraRange && mod->rule == r.key.name);
            }
        }
        if (!gives) continue;
        const Unit* su = battlefield_holder(s, a, unit, on_field);
        if (su == nullptr) continue;
        for (const Model& m : su->models) {
            if (contains(a.models, m.id) && source_reaches(ar, r, side, aura, *su, m, unit)) return true;
        }
    }
    return false;
}

// Calls f(record index, block) for each block of each effect that holds for `unit` (and `model`).
template <typename F>
void for_each_block(const GameState& s, const ArmyRulesState& ar, const Unit& unit, const Model* model, F&& f) {
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        for (const Side side : {Side::A, Side::B}) {
            const bool attached = std::any_of(ar.attachments.begin(), ar.attachments.end(), [ri, side](const RecordAttachment& a) {
                return a.record == ri && a.side == side;
            });
            if (!attached) continue;
            for (const RecordEffect& e : ar.records[ri].effects) {
                bool holds = false;
                if (e.when == RecordWhen::Aura) {
                    holds = aura_holds(s, ar, ri, side, e.aura, unit);
                } else {
                    holds = std::any_of(ar.attachments.begin(), ar.attachments.end(), [&](const RecordAttachment& a) {
                        return a.record == ri && a.side == side && own_effect_holds(e, a, unit, model);
                    });
                }
                if (!holds) continue;
                for (const RecordBlock& b : e.blocks) f(ri, b);
            }
        }
    }
}

bool is_attack_value(ModifiedValue v) {
    return v == ModifiedValue::Skill || v == ModifiedValue::Strength || v == ModifiedValue::ArmourPenetration ||
           v == ModifiedValue::Damage || v == ModifiedValue::HitRoll || v == ModifiedValue::WoundRoll;
}

Modifier sourced(const Modifier& m, std::uint32_t ri) {
    Modifier x = m;
    x.source.record = ri;
    return x;
}

}  // namespace

bool records_in_play(const GameState& state) noexcept { return rules_of(state) != nullptr; }

RecordValueEffects record_characteristic_effects(const GameState& state, const Unit& unit, const Model& model,
                                                 ModifiedValue value) {
    RecordValueEffects out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    for_each_block(state, *ar, unit, &model, [&](std::uint32_t ri, const RecordBlock& b) {
        if (const auto* m = std::get_if<RecordModify>(&b); m != nullptr && m->value == value) {
            out.modifiers.push_back(sourced(m->modifier, ri));
        } else if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
            if (std::find(ig->values.begin(), ig->values.end(), value) != ig->values.end()) out.ignore.detrimental = true;
        }
    });
    return out;
}

bool RecordAttackEffects::empty() const {
    return granted.empty() && modifiers.empty() && ignore.empty() && critical_hit_on == 6 && critical_wound_on == 6;
}

std::vector<Modifier> RecordAttackEffects::of(ModifiedValue value) const {
    std::vector<Modifier> out;
    for (const auto& [v, m] : modifiers) {
        if (v == value) out.push_back(m);
    }
    return out;
}

IgnoreModifiers RecordAttackEffects::ignores(ModifiedValue value) const {
    return IgnoreModifiers{std::find(ignore.begin(), ignore.end(), value) != ignore.end()};
}

RecordAttackEffects record_attack_effects(const GameState& state, const Unit& attacker, const Model& model,
                                          const WeaponProfile& profile, const Unit& target) {
    RecordAttackEffects out;
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return out;
    // The attacker's effects: its attacks' values, granted abilities, critical thresholds, ignored modifiers.
    for_each_block(state, *ar, attacker, &model, [&](std::uint32_t ri, const RecordBlock& b) {
        if (const auto* m = std::get_if<RecordModify>(&b)) {
            if (is_attack_value(m->value) && !m->attacks.against && attack_matches(m->attacks, profile, target)) {
                out.modifiers.emplace_back(m->value, sourced(m->modifier, ri));
            }
        } else if (const auto* g = std::get_if<RecordGrant>(&b)) {
            if (!g->weapon_ability || (g->weapons && *g->weapons != profile.kind)) return;
            const WeaponAbility& a = *g->weapon_ability;
            const bool own = std::find(profile.abilities.begin(), profile.abilities.end(), a) != profile.abilities.end();
            if (!own && std::find(out.granted.begin(), out.granted.end(), a) == out.granted.end()) out.granted.push_back(a);
        } else if (const auto* c = std::get_if<RecordCritical>(&b)) {
            if (!attack_matches(c->attacks, profile, target)) return;
            int& on = c->wound ? out.critical_wound_on : out.critical_hit_on;
            on = std::min(on, c->on);
        } else if (const auto* ig = std::get_if<RecordIgnoreModifiers>(&b)) {
            if (!attack_matches(ig->attacks, profile, target)) return;
            for (const ModifiedValue v : ig->values) {
                if (is_attack_value(v) && std::find(out.ignore.begin(), out.ignore.end(), v) == out.ignore.end()) {
                    out.ignore.push_back(v);
                }
            }
        }
    });
    // The target's: attacks against it (05.04.02 Modifying Damage, and the others' values), of the attack's type.
    for_each_block(state, *ar, target, nullptr, [&](std::uint32_t ri, const RecordBlock& b) {
        const auto* m = std::get_if<RecordModify>(&b);
        if (m == nullptr || !m->attacks.against || !is_attack_value(m->value)) return;
        if (m->attacks.type && *m->attacks.type != profile.kind) return;
        out.modifiers.emplace_back(m->value, sourced(m->modifier, ri));
    });
    return out;
}

void add_record_weapon_abilities(const GameState& state, const Unit& unit, const Model& model,
                                 const WeaponProfile& profile, WeaponAbilities& out) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return;
    for_each_block(state, *ar, unit, &model, [&](std::uint32_t ri, const RecordBlock& b) {
        const auto* g = std::get_if<RecordGrant>(&b);
        if (g == nullptr || !g->weapon_ability || (g->weapons && *g->weapons != profile.kind)) return;
        const WeaponAbility& a = *g->weapon_ability;
        if (std::find(profile.abilities.begin(), profile.abilities.end(), a) != profile.abilities.end()) return;
        for (const SourcedAbility& x : out.granted()) {
            if (x.ability == a) return;
        }
        out.grant(SourcedAbility{a, ModifierSource{std::nullopt, ri}});
    });
}

bool record_cover(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return false;
    bool cover = false;
    for_each_block(state, *ar, unit, nullptr, [&cover](std::uint32_t, const RecordBlock& b) {
        cover = cover || std::holds_alternative<RecordCover>(b);
    });
    return cover;
}

int battle_shock_dice(const GameState& state, const Unit& unit) {
    const ArmyRulesState* ar = rules_of(state);
    if (ar == nullptr) return 2;
    int dice = 2;
    for_each_block(state, *ar, unit, nullptr, [&dice](std::uint32_t, const RecordBlock& b) {
        if (const auto* c = std::get_if<RecordRollChange>(&b)) dice = std::max(dice, c->dice);
    });
    return dice;
}

}  // namespace wh40k::core
