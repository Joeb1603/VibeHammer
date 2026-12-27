#include "dice_cards.hpp"

#include <algorithm>
#include <optional>
#include <type_traits>
#include <variant>
#include <utility>

#include "army_rules_view.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/secondaries.hpp"
#include "core/dice/modifiers.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/events.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/stratagem_effects.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/triggered_rules.hpp"
#include "core/state/queries.hpp"
#include "action_text.hpp"
#include "card_text.hpp"
#include "charge_card.hpp"
#include "datasheet_view.hpp"
#include "event_text.hpp"
#include "unit_style.hpp"

namespace wh40k::client {

namespace {

namespace ev = core::event;

std::string unit_name(const core::GameState& state, core::UnitId id) {
    return unit_display_name(state, id);  // D-065: "Termagants 2" when its side has several units
}

core::Side side_of(const core::GameState& state, core::UnitId id, core::Side fallback) {
    const core::Unit* u = state.find_unit(id);
    return u != nullptr ? u->side : fallback;
}

core::Side other(core::Side s) { return s == core::Side::A ? core::Side::B : core::Side::A; }

// D-190 part 25: who a Charge roll can reach, with what and how likely: before the roll, while it can be re-rolled and once
// it has failed (the unit hasn't moved). Only what the roll is once the unit moves, with nobody in reach, or when a failed
// charge's [HARPOONED] or taking to the skies (`skies`) is no longer in the state to be counted.
std::string charge_need(const core::GameState& state, core::UnitId unit, bool skies = false) {
    std::string need = "2D6: how far the charge can move (it must end in engagement range)";
    const core::Unit* u = state.find_unit(unit);
    if (u == nullptr || state.flow.move || u->turn_flags.made_charge_move) return need;
    const bool in_progress = state.flow.charge && state.flow.charge->unit == unit;
    if (!in_progress && (skies || !u->turn_flags.harpooned.empty())) return need;
    const std::vector<std::string> lines = charge_need_lines(state, unit);
    if (lines.empty()) return need;
    need = "2D6: " + lines.front();
    for (std::size_t i = 1; i < lines.size(); ++i) need += "; " + lines[i];
    return need;
}

std::string plural(int n, const std::string& one, const std::string& many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

// M149 (D-151): a roll table's rows in words, from the record's structure (D-135): "1: 1 mortal wound; 2-4: D3 mortal
// wounds; 5-6: 2D3 mortal wounds (psychic, 22.03)".
std::string table_text(const std::vector<core::RecordTableRow>& table) {
    std::string s;
    bool psychic = false;
    for (const core::RecordTableRow& row : table) {
        const std::string faces =
            row.from == row.to ? std::to_string(row.from) : std::to_string(row.from) + "-" + std::to_string(row.to);
        if (!row.mortal_wounds) {  // M159 (D-165): a row of the effect's blocks, or of nothing
            s += (s.empty() ? "" : "; ") + faces + (row.option != 0 ? ": its effect " + std::to_string(row.option)
                                                                    : std::string(": nothing"));
            continue;
        }
        const bool one = row.mortal_wounds->amount.is_fixed() && row.mortal_wounds->amount.fixed_value() == 1;
        s += (s.empty() ? "" : "; ") + faces + ": " + core::to_string(row.mortal_wounds->amount) +
             (one ? " mortal wound" : " mortal wounds");
        psychic = psychic || row.mortal_wounds->psychic;
    }
    return s + (psychic ? " (psychic, 22.03)" : "");
}

// M149 (D-151): the step a rule's roll is for, while it resolves: a heal (app 02.02.04 / 01.02.03) or a table.
const core::RecordStep* running_step(const core::GameState& state) {
    if (!state.flow.rule_running || !state.army_rules) return nullptr;
    const core::RuleResolution& res = *state.flow.rule_running;
    if (res.rule.record >= state.army_rules->records.size()) return nullptr;
    const core::RuleRecord& r = state.army_rules->records[res.rule.record];
    if (res.rule.effect >= r.effects.size() || res.step >= r.effects[res.rule.effect].steps.size()) return nullptr;
    return &r.effects[res.rule.effect].steps[res.step];
}

// What the attacks in the log so far are (04.03): who attacks, with which batches and weapons.
struct AttackContext {
    std::optional<core::UnitId> attacker;
    std::vector<core::AttackBatch> batches;
    core::AttackContext context;  // M145 (D-147): the batches' context, from AttackBatchesGathered
    std::vector<core::WeaponSelection> selections;  // the attacker's last ShootingStarted / MeleeAttacksDeclared
    bool melee = false;
    core::ShootingType shooting_type = core::ShootingType::Normal;  // the last ShootingStarted's
    std::optional<std::size_t> batch;  // the batch being resolved
    std::vector<core::AllocationGroup> groups;  // the current target's groups, in allocation order
    bool attacking = false;  // since the last AttackBatchesGathered, no move has started (24.15 vs 09.07 hazards)
};

// The weapon profile a batch attacks with (its first selection), e.g. "Bolt Rifle - Focused Fire".
std::string weapon_name(const core::GameState& state, const AttackContext& c, const core::AttackBatch& batch) {
    if (batch.selections.empty() || batch.selections.front() >= c.selections.size()) return "";
    const core::WeaponSelection& s = c.selections[batch.selections.front()];
    for (const core::Unit& u : state.units) {
        for (const core::Model& m : u.models) {
            if (m.id != s.attacker || s.weapon_index >= m.weapons.size()) continue;
            const core::Weapon& w = m.weapons[s.weapon_index];
            return s.profile_index < w.profiles.size() ? w.profiles[s.profile_index].name : w.name;
        }
    }
    return "";  // the model has been destroyed since
}

const core::AttackBatch* current_batch(const AttackContext& c) {
    return c.batch && *c.batch < c.batches.size() ? &c.batches[*c.batch] : nullptr;
}

// M153 (D-155): the records' part of the batch's attacks for `roll`, each modifier with its source (core's
// selection_attack_values for the batch's first selection; none unless they give exactly the batch's profile).
std::vector<EffectLine> record_lines(const core::GameState& state, const AttackContext& c, AttackRoll roll) {
    const core::AttackBatch* batch = current_batch(c);
    if (batch == nullptr || batch->selections.empty() || batch->selections.front() >= c.selections.size()) return {};
    return selection_record_lines(state, c.selections[batch->selections.front()], c.context, roll, &batch->profile);
}

void append(std::vector<EffectLine>& notes, std::vector<EffectLine> lines) {
    for (EffectLine& l : lines) notes.push_back(std::move(l));
}

const core::WeaponProfile* selection_profile(const core::GameState& state, const core::WeaponSelection& s) {
    const core::Model* m = core::find_model(state, s.attacker);
    if (m == nullptr || s.weapon_index >= m->weapons.size()) return nullptr;
    const core::Weapon& w = m->weapons[s.weapon_index];
    return s.profile_index < w.profiles.size() ? &w.profiles[s.profile_index] : nullptr;
}

// D-037: how many dice the batch gathered and what the weapon's abilities did to them (core's
// ability_effects for the context the batch was made with). Batches hold identical attacks (D-006), so
// one profile speaks for them all; abilities that act elsewhere ([ASSAULT], [CLOSE-QUARTERS]) are left out.
std::vector<EffectLine> attack_notes(const core::GameState& state, const AttackContext& c) {
    const core::AttackBatch* batch = current_batch(c);
    if (batch == nullptr || batch->selections.empty()) return {};
    std::vector<core::WeaponSelection> sels;
    for (const std::size_t i : batch->selections) {
        if (i < c.selections.size()) sels.push_back(c.selections[i]);
    }
    if (sels.empty()) return {};
    const core::WeaponProfile* p = selection_profile(state, sels.front());
    if (p == nullptr) return {};  // the attacker has been destroyed since
    std::vector<EffectLine> notes;
    notes.push_back({std::to_string(batch->attack_dice) + " attack dice from " + plural(static_cast<int>(sels.size()),
                     "model", "models"), EffectKind::Info});
    const std::optional<core::ShootingType> shooting =
        c.melee ? std::nullopt : std::optional<core::ShootingType>(c.shooting_type);
    // D-190 part 27: critical_lines says what a critical hit does, so the abilities it names are left out here.
    core::WeaponProfile rest = *p;
    if (batch->profile.skill && !batch->profile.snap_shooting) {
        const auto& in_play = batch->profile.attack_time_abilities;
        std::erase_if(rest.abilities, [&in_play](const core::WeaponAbility& x) {
            const bool critical = std::holds_alternative<core::ability::LethalHits>(x) ||
                                  std::holds_alternative<core::ability::SustainedHits>(x);
            return critical && std::any_of(in_play.begin(), in_play.end(),
                                           [&x](const core::WeaponAbility& y) { return y.index() == x.index(); });
        });
    }
    for (EffectLine& line : effect_lines(rest, sels, c.context, shooting, state.find_unit(batch->target))) {
        if (line.kind != EffectKind::Info) notes.push_back(std::move(line));
    }
    // D-073: 10.06 / 17.03 and the D-011 cap.
    for (EffectLine& line : hit_modifier_lines(sels, batch->profile.hit_modifier)) notes.push_back(std::move(line));
    // M88 (D-089): 13.08 (the batch's skill already has it: one less is the weapon's).
    if (batch->profile.skill && !sels.empty() && sels.front().benefit_of_cover) {
        for (EffectLine& line : cover_lines(sels, *batch->profile.skill - 1, state.find_unit(batch->target))) {
            notes.push_back(std::move(line));
        }
    }
    append(notes, record_lines(state, c, AttackRoll::Hit));  // M153 (D-155)
    return notes;
}

std::string attack_purpose(const core::GameState& state, const AttackContext& c) {
    const core::AttackBatch* batch = current_batch(c);
    if (!c.attacker || batch == nullptr) return "";
    std::string text = unit_name(state, *c.attacker) + (c.melee ? " fighting " : " shooting ") +
                       unit_name(state, batch->target);
    if (const std::string weapon = weapon_name(state, c, *batch); !weapon.empty()) text += " (" + weapon + ")";
    return text;
}

// D-181 (item 12): whether a critical hit changes anything for these attacks (Lethal Hits, Sustained Hits, a lower
// critical threshold, Hive Predators' pool): only then does a hit card mention critical hits.
bool critical_hits_matter(const core::AttackProfile& p) {
    if (p.critical_hit_on < 6 || p.critical_hit_on_success < 6 || p.precision_on_critical_hit) return true;
    for (const core::WeaponAbility& a : p.attack_time_abilities) {
        if (std::holds_alternative<core::ability::LethalHits>(a) || std::holds_alternative<core::ability::SustainedHits>(a)) {
            return true;
        }
    }
    return false;
}

// D-181: the same for a critical wound (Devastating Wounds, Anti, a lower threshold, AP on a critical wound).
bool critical_wounds_matter(const core::AttackProfile& p) {
    if (p.critical_wound_on < 6 || p.critical_wound_on_success < 6 || p.critical_wound_ap) return true;
    for (const core::WeaponAbility& a : p.attack_time_abilities) {
        if (std::holds_alternative<core::ability::DevastatingWounds>(a) || std::holds_alternative<core::ability::Anti>(a)) {
            return true;
        }
    }
    return false;
}

std::string plus(int v) { return std::to_string(v) + "+"; }

std::string signed_text(int v) { return (v > 0 ? "+" : "") + std::to_string(v); }

// D-181 (item 12): a wound roll's working: S against T, as 05.02's table compares them.
std::string strength_vs_toughness(int s, int t) {
    const std::string st = "S" + std::to_string(s);
    const std::string tt = "T" + std::to_string(t);
    if (s >= 2 * t) return st + " is at least double " + tt + ", so each wound roll needs a 2+.";
    if (s > t) return st + " is higher than " + tt + ", so each wound roll needs a 3+.";
    if (s == t) return st + " is the same as " + tt + ", so each wound roll needs a 4+.";
    if (2 * s <= t) return st + " is half " + tt + " or less, so each wound roll needs a 6+.";
    return st + " is lower than " + tt + ", so each wound roll needs a 5+.";
}

// An ability a rule grants the weapon, as core's weapon_abilities has it for this model now; not one the profile has
// itself (the same ability with another X, [ANTI-VEHICLE 4+] beside [ANTI-INFANTRY 4+], is a grant to show).
struct GrantedAbility {
    core::WeaponAbility ability;
    std::string source;  // the rule's name, "" when it has none to show
};

std::vector<GrantedAbility> granted_abilities(const core::GameState& state, const AttackContext& c,
                                              const core::WeaponSelection& sel, const core::WeaponProfile& p) {
    const core::Unit* attacker = c.attacker ? state.find_unit(*c.attacker) : nullptr;
    const core::Model* model = core::find_model(state, sel.attacker);
    if (attacker == nullptr || model == nullptr) return {};
    std::vector<GrantedAbility> out;
    const core::WeaponAbilities in_play = core::weapon_abilities(state, *attacker, *model, p);
    for (const core::SourcedAbility& g : in_play.granted()) {
        if (std::find(p.abilities.begin(), p.abilities.end(), g.ability) != p.abilities.end()) continue;
        out.push_back({g.ability, modifier_source_name(state, g.source)});
    }
    return out;
}

// D-190 part 27 (Joe's playtest of 2026-12-26: "does this have critical hits then"): what a critical hit or wound does
// for these attacks and the ability that does it, with the rule that grants one the weapon hasn't itself: "Critical hit
// (6): wounds without a wound roll, [LETHAL HITS] (Onslaught)". Nothing when a critical changes nothing.
std::vector<EffectLine> critical_lines(const core::GameState& state, const AttackContext& c, core::RollKind roll) {
    const core::AttackBatch* batch = current_batch(c);
    if (batch == nullptr) return {};
    const core::AttackProfile& ap = batch->profile;
    const bool hit = roll == core::RollKind::Hit;
    // Torrent makes no hit rolls, and snap shooting's hits are never critical (15.09).
    if (hit && (!ap.skill || ap.snap_shooting)) return {};

    std::vector<GrantedAbility> grants;
    if (!batch->selections.empty() && batch->selections.front() < c.selections.size()) {
        const core::WeaponSelection& sel = c.selections[batch->selections.front()];
        if (const core::WeaponProfile* p = selection_profile(state, sel)) grants = granted_abilities(state, c, sel, *p);
    }
    // " (Onslaught)" for the ability when a rule grants it: compared without its target condition, which an attack's
    // abilities have met and dropped (24.01). The weapon's own [SUSTAINED HITS 1] isn't a granted [SUSTAINED HITS 2].
    const auto source = [&grants](const core::WeaponAbility& ability) -> std::string {
        for (const GrantedAbility& g : grants) {
            core::WeaponAbility granted = g.ability;
            std::visit([](auto& x) { if constexpr (requires { x.only_against; }) x.only_against = {}; }, granted);
            if (granted == ability && !g.source.empty()) return " (" + g.source + ")";
        }
        return {};
    };
    // 24.02: of several [SUSTAINED HITS X], only the one core applies.
    const std::optional<core::DiceExpr> random_x = core::random_sustained_hits(ap);
    const auto applied = [&ap, &random_x](const core::ability::SustainedHits& s) {
        return random_x ? s.random == random_x : !s.random && s.x == core::sustained_hits(ap);
    };
    const bool devastating = core::devastating_wounds(ap);
    std::vector<std::string> does;
    for (const core::WeaponAbility& a : ap.attack_time_abilities) {
        if (hit && std::holds_alternative<core::ability::LethalHits>(a)) {
            // 24.23: with [DEVASTATING WOUNDS] too, the attacker chooses (D-104).
            does.push_back((devastating ? "can wound without a wound roll, " : "wounds without a wound roll, ") +
                           weapon_ability_label(a) + source(a));
        } else if (const auto* s = std::get_if<core::ability::SustainedHits>(&a); hit && s != nullptr && applied(*s)) {
            const std::string x = s->random ? core::to_string(*s->random) : std::to_string(s->x);
            does.push_back("+" + x + (x == "1" ? " hit, " : " hits, ") + weapon_ability_label(a) + source(a));
        } else if (!hit && std::holds_alternative<core::ability::DevastatingWounds>(a)) {
            does.push_back("mortal wounds instead of a save, " + weapon_ability_label(a) + source(a));
        }
    }
    if (hit && ap.precision_on_critical_hit) does.push_back("can be allocated to a CHARACTER, [PRECISION]");
    if (!hit && ap.critical_wound_ap) does.push_back("AP " + std::to_string(*ap.critical_wound_ap));
    // 10.07 (D-103): an indirect hit roll that fails whatever the skill is never critical.
    const int lowest = hit ? ap.unmodified_hit_fails_to + 1 : 1;
    const int on = std::max(lowest, hit ? ap.critical_hit_on : ap.critical_wound_on);
    // M163 (D-169): a lower threshold for a roll that succeeds.
    const int on_success = std::max(lowest, hit ? ap.critical_hit_on_success : ap.critical_wound_on_success);
    // A critical always succeeds, so a lower threshold alone matters too ([ANTI]: wounds on a 4+ whatever the T).
    if (does.empty() && on < 6) does.push_back(hit ? "always hits" : "always wounds");
    const std::string when = on_success < on ? "a successful " + plus(on_success) : on < 6 ? plus(on) : std::string("6");
    std::vector<EffectLine> out;
    std::vector<std::string> said;  // an ability the weapon has and a rule grants too is said once (24.02)
    for (const std::string& what : does) {
        if (std::find(said.begin(), said.end(), what) != said.end()) continue;
        said.push_back(what);
        out.push_back({(hit ? "Critical hit (" : "Critical wound (") + when + "): " + what, EffectKind::Active});
    }
    return out;
}

// D-181 (item 12): the attacker's weapon line and the target's profile for an attack roll, the stats that decide the
// roll marked, and the working. nullopt when the batch, its weapon or its target can't be found (a destroyed model).
std::optional<Matchup> attack_matchup(const core::GameState& state, const AttackContext& c, core::RollKind roll) {
    const core::AttackBatch* batch = current_batch(c);
    if (batch == nullptr || batch->selections.empty() || batch->selections.front() >= c.selections.size()) return std::nullopt;
    const core::WeaponSelection& sel = c.selections[batch->selections.front()];
    const core::WeaponProfile* p = selection_profile(state, sel);
    const core::Unit* target = state.find_unit(batch->target);
    if (p == nullptr || target == nullptr || target->models.empty()) return std::nullopt;
    const core::AttackProfile& ap = batch->profile;
    const bool hit = roll == core::RollKind::Hit;
    const bool wound = roll == core::RollKind::Wound;
    const bool save = roll == core::RollKind::Save;
    const bool damage = roll == core::RollKind::Damage;

    Matchup m;
    m.attacker.title = (c.attacker ? unit_name(state, *c.attacker) + ": " : std::string()) + p->name;
    const bool melee = p->kind == core::WeaponKind::Melee;
    m.attacker.stats.push_back({"A", core::to_string(p->attacks), false});
    m.attacker.stats.push_back({melee ? "WS" : "BS", p->skill ? plus(*p->skill) : std::string("N/A"), hit});
    m.attacker.stats.push_back({"S", std::to_string(ap.strength), wound});
    m.attacker.stats.push_back({"AP", std::to_string(ap.armour_penetration), save});
    m.attacker.stats.push_back({"D", core::to_string(ap.damage), damage});
    for (const core::WeaponAbility& a : p->abilities) {
        m.attacker.keywords += (m.attacker.keywords.empty() ? "" : " ") + weapon_ability_label(a);
    }
    // Look A (D-190, Joe's playtest of 2026-12-26): an ability a rule grants the weapon, beside its own with the rule
    // that grants it ("[LETHAL HITS] (Onslaught)").
    for (const GrantedAbility& g : granted_abilities(state, c, sel, *p)) {
        m.attacker.keywords += (m.attacker.keywords.empty() ? "" : " ") + weapon_ability_label(g.ability) +
                               (g.source.empty() ? std::string() : " (" + g.source + ")");
    }

    // The target's profile: the first group in allocation order when known (its Sv, InSv and W), else its first model.
    const core::Model& first = target->models.front();
    const int toughness = core::target_toughness(state, *target);
    std::optional<int> sv;
    std::optional<int> inv;
    int w = 0;
    if (!c.groups.empty() && batch->target == target->id) {
        sv = c.groups.front().save;
        inv = c.groups.front().invuln_save;
        w = c.groups.front().wounds;
    } else {
        const core::Modified s = core::model_save(state, *target, first, p->kind);
        const core::Modified i = core::model_invuln_save(state, *target, first, p->kind);
        if (!s.none) sv = s.value;
        if (!i.none) inv = i.value;
        w = core::model_wounds(*target, first).value;
    }
    m.target.title = unit_name(state, target->id);
    m.target.stats.push_back({"T", std::to_string(toughness), wound});
    m.target.stats.push_back({"Sv", sv ? plus(*sv) : std::string("-"), save});
    if (inv) m.target.stats.push_back({"InSv", plus(*inv), save});
    m.target.stats.push_back({"W", std::to_string(w), damage});
    if (wound) m.wound_table = wound_table(ap.strength, toughness);  // Look A (D-190)

    if (hit) {
        if (!ap.skill) {
            m.working = "Torrent: every attack hits automatically, so nothing is rolled.";
        } else if (ap.snap_shooting) {
            m.working = "Snap shooting: only a roll of " + plus(ap.snap_hits_on.value_or(6)) + " hits, whatever the " +
                        (melee ? "WS" : "BS") + ".";
        } else {
            const int skill = *ap.skill;
            const int applied = core::cap_hit_wound_modifier(ap.hit_modifier);
            const bool hits_on_sixes = ap.unmodified_hit_fails_to == 5 && sel.hit_fails_to != 5;  // M207 (D-237)
            m.working = std::string(melee ? "WS " : "BS ") + plus(skill) + ": each roll of " + plus(skill) + " hits.";
            if (p->skill && *p->skill != skill) {
                // The characteristic's modifiers: the benefit of cover worsens it, Plunging Fire and rules can improve
                // it (attack_values); which ones apply is the hit card's notes'.
                m.working = std::string(melee ? "WS " : "BS ") + plus(*p->skill) +
                            (skill > *p->skill ? " is worsened to " : " is improved to ") + plus(skill) +
                            ": each roll of " + plus(skill) + " hits.";
            }
            if (applied != 0) {
                m.working += " With " + signed_text(applied) + " to the roll, a " + plus(std::clamp(skill - applied, 2, 6)) +
                             " hits.";
            }
            const int need = std::clamp(skill - applied, 2, 6);
            const int base = p->skill.value_or(skill);
            // The modifier: the characteristic's change and the roll's, as applied (before the 2+/6+ bounds, as the
            // wound table shows its own); the result: what a die needs, Indirect shooting's floor included (10.07).
            const int modifier = (base - skill) + applied;
            const int shown = ap.unmodified_hit_fails_to > 1 ? std::max(need, ap.unmodified_hit_fails_to + 1) : need;
            WorkingTable t{melee ? "WS" : "BS", plus(base), modifier == 0 ? "none" : signed_text(modifier),
                           plus(std::min(shown, 6))};
            m.table = t;
            if (hits_on_sixes) {
                // M207 (D-237): a rule's shooting in which only an unmodified 6 hits (Counterstrategist).
                m.working += " An unmodified roll of 5 or less always fails, so only a 6+ hits.";
            } else if (ap.unmodified_hit_fails_to > 1 && ap.unmodified_hit_fails_to + 1 > need) {
                // 10.07: Indirect shooting fails an unmodified roll up to N whatever the BS and its modifiers.
                m.working += " Indirect shooting: an unmodified roll of " + std::to_string(ap.unmodified_hit_fails_to) +
                             " or less always fails, so only a " + plus(ap.unmodified_hit_fails_to + 1) + " hits.";
            } else if (ap.unmodified_hit_fails_to > 1) {
                m.working += " Indirect shooting: an unmodified roll of " + std::to_string(ap.unmodified_hit_fails_to) +
                             " or less always fails.";
            } else {
                m.working += " A 1 always fails.";
            }
        }
    } else if (wound) {
        m.working = strength_vs_toughness(ap.strength, toughness);
        const int applied = core::cap_hit_wound_modifier(ap.wound_modifier);
        if (applied != 0) m.working += " With " + signed_text(applied) + " to the roll.";
        int base = 0;
        for (const WoundTableRow& r : m.wound_table) {
            if (r.applies) base = r.need;
        }
        if (base > 0) {
            const int need = std::clamp(base - applied, 2, 6);
            m.table = WorkingTable{"S " + std::to_string(ap.strength) + " vs T " + std::to_string(toughness), plus(base),
                                   applied == 0 ? "none" : signed_text(applied), plus(need)};
        }
    } else if (save) {
        const int ap_value = ap.armour_penetration;
        if (sv) {
            const int armour = std::max(2, *sv - ap_value);
            m.working = ap_value == 0 ? "Sv " + plus(*sv) + " and AP 0, so each save needs a " + plus(armour) + "."
                                      : "Sv " + plus(*sv) + " worsened by AP " + std::to_string(ap_value) +
                                            ", so each save needs a " + plus(armour) + ".";
            if (inv && *inv < armour) {
                m.working += " The invulnerable save " + plus(*inv) + " ignores AP and is better, so it is used.";
            }
        } else if (inv) {
            m.working = "No armour save; the invulnerable save " + plus(*inv) + " is used.";
        } else {
            m.working = "No save.";
        }
        if (sv || inv) {
            WorkingTable t;
            t.base_label = "Sv";
            t.base = sv ? plus(*sv) : std::string("-");
            t.modifier = ap_value == 0 ? std::string("none") : "AP " + std::to_string(ap_value);
            t.result = sv ? plus(std::max(2, *sv - ap_value)) : std::string("-");
            if (inv) {
                t.invuln = plus(*inv);
                t.invuln_used = !sv || *inv < std::max(2, *sv - ap_value);
            }
            m.table = t;
        }
        if (sv || inv) m.working += " A 1 always fails.";
    } else if (damage) {
        m.working = "Each attack that gets through does " + core::to_string(ap.damage) + " damage; a model with W" +
                    std::to_string(w) + " is destroyed once it has lost them all, and extra damage is lost.";
    }
    return m;
}

// D-185: whether the batch's critical hits / wounds change anything (no batch: say so, as before). Only then is a 6
// gold and counted as critical on the card.
bool batch_criticals_matter(const AttackContext& c, core::RollKind kind) {
    const core::AttackBatch* batch = current_batch(c);
    if (batch == nullptr) return true;
    return kind == core::RollKind::Hit ? critical_hits_matter(batch->profile) : critical_wounds_matter(batch->profile);
}

// What the batch's hit rolls need (05.01).
std::string hit_need(const AttackContext& c) {
    const core::AttackBatch* batch = current_batch(c);
    if (batch == nullptr) return "";
    if (!batch->profile.skill) return "Hits automatically (Torrent)";
    // M96 (D-097): 15.09 snap shooting: only an unmodified 6, whatever the BS and the modifiers, and not critical.
    if (batch->profile.snap_shooting) return "Need 6 to hit (snap shooting, 15.09): an unmodified 6, not a critical hit";
    // M207 (D-237): a rule's shooting in which only an unmodified 6 hits (Counterstrategist), whatever the BS too.
    if (c.context.hits_on_sixes) {
        const std::string six = "Need 6 to hit: an unmodified 6";
        return critical_hits_matter(batch->profile) ? six + ", a critical hit" : six;
    }
    std::string need = "Need " + std::to_string(*batch->profile.skill) + "+ to hit";
    // D-011: the modifier applied is the capped net (D-073: 10.06 and 17.03 can make it -2).
    const int net = batch->profile.hit_modifier;
    const int applied = core::cap_hit_wound_modifier(net);
    if (applied != 0) {
        need += " (modifier " + std::string(applied > 0 ? "+" : "") + std::to_string(applied);
        // D-181 (item 12): what that makes the roll needed (an unmodified 1 always fails, a 6 always hits).
        need += ", so a " + std::to_string(std::clamp(*batch->profile.skill - applied, 2, 6)) + "+ hits";
        if (applied != net) need += "; capped from " + std::to_string(net) + ", D-011";
        need += ")";
    }
    // D-181 (item 12): critical hits are mentioned only when they change something for these attacks.
    return critical_hits_matter(batch->profile) ? need + "; an unmodified " + plus(batch->profile.critical_hit_on) +
                                                       " is a critical hit"
                                                 : need;
}

// What the batch's wound rolls need (05.02), given the required result.
std::string wound_need(const AttackContext& c, int required) {
    std::string need = "Need " + std::to_string(required) + "+ to wound";
    const core::AttackBatch* batch = current_batch(c);
    // D-181 (item 12): critical wounds only when they change something.
    if (batch == nullptr || critical_wounds_matter(batch->profile)) {
        need += "; an unmodified " + plus(batch != nullptr ? batch->profile.critical_wound_on : 6) + " is a critical wound";
    }
    if (batch != nullptr && core::twin_linked(batch->profile)) {
        need += "; [TWIN-LINKED]: the attacker may re-roll any of them (24.38)";
    }
    return need;
}

// D-069: a random D's damage rolls.
std::string damage_need(const AttackContext& c) {
    const core::AttackBatch* batch = current_batch(c);
    const core::DiceExpr d = batch != nullptr ? batch->profile.damage : core::DiceExpr{};
    return "Random D (" + core::to_string(d) +
           "): rolled for each attack that inflicts damage, once its model is selected (D-069); excess damage is lost";
}

// Who saves against whom (05.03), and what the save rolls need against the first group in allocation order.
// D-181 (item 5): why the defender is rolling: "Genestealers 8 are shooting Havocs (Rending claws): roll Havocs' saves".
std::string save_purpose(const core::GameState& state, const AttackContext& c, core::UnitId target) {
    const std::string name = unit_name(state, target);
    if (!c.attacker) return name + " saving";
    std::string purpose = unit_name(state, *c.attacker) + (c.melee ? " is fighting " : " is shooting ") + name;
    if (const core::AttackBatch* batch = current_batch(c)) {
        if (const std::string weapon = weapon_name(state, c, *batch); !weapon.empty()) purpose += " (" + weapon + ")";
    }
    return purpose + ": roll the saves for " + name;
}

int armour_penetration(const AttackContext& c) {
    const core::AttackBatch* batch = current_batch(c);
    return batch != nullptr ? batch->profile.armour_penetration : 0;
}

std::string save_need(const AttackContext& c) {
    const int ap = armour_penetration(c);
    // D-024: core's 05.04 check, against the first group in allocation order (each V1 unit has one group).
    const core::AllocationGroup* group = c.groups.empty() ? nullptr : &c.groups.front();
    if (group == nullptr) return "";
    std::string need;
    if (group->save) {
        need = "Need " + std::to_string(std::max(2, *group->save - ap)) + "+ to save (Sv " +
               std::to_string(*group->save) + "+, AP " + std::to_string(ap) + ")";
    }
    if (group->invuln_save) {
        need += (need.empty() ? "Need " : "; or ") + std::to_string(*group->invuln_save) + "+ invulnerable";
    }
    return need.empty() ? "No save" : need + "; an unmodified 1 always fails";
}

// D-096 (M95): the roll a card shows, as core names it (decision::RollDice's kind and unit).
void identify(DiceCard& card, core::RollKind roll, std::optional<core::UnitId> unit) {
    card.roll = roll;
    if (unit) card.unit = *unit;
}

// D-181 (item 13): the text of a rule by name, for a re-roll's card: the first unit ability of that name in the game
// (a datasheet's or an army rule's text as the datasheet carries it); empty when none has it.
std::string rule_text_of(const core::GameState& state, const std::string& name) {
    for (const core::Unit& u : state.units) {
        for (const core::AbilityText& a : u.abilities) {
            if (a.name == name) return clean_ability_text(a.text);
        }
    }
    return "";
}

// D-181 (item 13): "a 1 became a 5, a 1 became a 2" (no die indices: they read as values).
std::string became(const std::vector<int>& before, const std::vector<int>& after, const std::vector<std::size_t>& dice,
                   bool set) {
    std::string text;
    for (const std::size_t d : dice) {
        if (d >= before.size() || d >= after.size()) continue;
        text += (text.empty() ? "" : ", ") + std::string("a ") + std::to_string(before[d]) + (set ? " was set to a " : " became a ") +
                std::to_string(after[d]);
    }
    return text;
}

// D-181 (item 13): the re-rolled dice on their own, before and after, from the whole roll's new faces.
void mark_rerolled_dice(DiceCard& card, const std::vector<int>& before, const std::vector<std::size_t>& dice) {
    for (const std::size_t d : dice) {
        if (d >= card.dice.size()) continue;
        card.dice[d].rerolled = true;
        DieFace old = card.dice[d];
        old.value = d < before.size() ? before[d] : 0;
        old.pass = false;  // it is re-rolled because it failed (or the player wanted it again)
        old.critical = false;
        old.rerolled = false;
        card.rerolled_from.push_back(old);
        card.rerolled_to.push_back(card.dice[d]);
    }
}

// D-096: the card of a Command Re-roll (15.02): the roll's own card built from its new dice, the re-rolled die (each
// die of a charge roll, re-rolled in full) marked, with its old and new faces.
// M147 (D-149): the card of a record's re-roll or roll change: the roll's own card from its new dice, the dice changed
// marked.
void mark_rule_change(const core::GameState& state, DiceCard& card, const core::event::RollChangedByRule& e) {
    std::string rules;
    for (const std::string& r : e.rules) rules += (rules.empty() ? "" : ", ") + r;
    card.title = (rules.empty() ? std::string("A rule") : rules) + ": " + card.title;
    card.rule = e.set_to ? "01.05.08" : "01.05.02";
    if (e.rules.size() == 1) {
        card.rule_name = e.rules.front();
        card.rule_text = rule_text_of(state, e.rules.front());
    }
    mark_rerolled_dice(card, e.before, e.dice);
    const std::string change = became(e.before, e.after, e.dice, e.set_to.has_value());
    if (!change.empty()) {
        card.result = (e.set_to ? "Set " : "Re-rolled ") + plural(static_cast<int>(e.dice.size()), "die", "dice") + ": " +
                      change + ". " + card.result;
    }
}

void mark_reroll(DiceCard& card, const core::event::DiceRerolled& e) {
    card.title = "Command Re-roll: " + card.title;
    card.rule = "15.02";
    std::string change;
    const auto faces = [](const std::vector<int>& dice) {
        std::string text;
        for (const int d : dice) text += (text.empty() ? "" : " + ") + std::to_string(d);
        return text;
    };
    if (e.die) {
        mark_rerolled_dice(card, e.before, {*e.die});
        change = "Re-rolled 1 die: " + became(e.before, e.after, {*e.die}, false);
    } else {
        std::vector<std::size_t> all;
        for (std::size_t d = 0; d < card.dice.size(); ++d) all.push_back(d);
        mark_rerolled_dice(card, e.before, all);
        change = "Re-rolled the whole roll: " + faces(e.before) + " became " + faces(e.after);
    }
    if (!change.empty()) card.result = change + ". " + card.result;
}

DiceCard hit_card(const core::GameState& state, const AttackContext& c, const core::HitRolls& rolls) {
    DiceCard card{"Hit rolls", attack_purpose(state, c), "", "", "05.01", core::Side::A, {}};
    card.notes = critical_lines(state, c, core::RollKind::Hit);
    append(card.notes, attack_notes(state, c));
    if (c.attacker) card.roller = side_of(state, *c.attacker, core::Side::A);
    identify(card, core::RollKind::Hit, c.attacker);
    card.need = hit_need(c);
    card.matchup = attack_matchup(state, c, core::RollKind::Hit);  // D-181 (item 12)
    int hits = 0;
    int criticals = 0;
    const bool matter = batch_criticals_matter(c, core::RollKind::Hit);  // D-185
    for (const core::HitRoll& r : rolls.rolls) {
        DieFace d;
        d.value = r.unmodified.value_or(0);
        d.critical = matter && r.outcome == core::HitOutcome::CriticalHit;
        d.pass = r.outcome != core::HitOutcome::Fail;
        hits += d.pass ? 1 : 0;
        criticals += d.critical ? 1 : 0;
        card.dice.push_back(d);
    }
    hits += rolls.sustained_hits;  // 24.36: hits without a die of their own
    card.result = plural(hits, "hit", "hits");
    if (criticals > 0) card.result += " (" + std::to_string(criticals) + " critical)";
    if (hits == 0) card.result += ", so there is nothing to wound or save";  // D-181 (item 6)
    if (rolls.sustained_hits > 0) {
        card.result += ", " + std::to_string(rolls.sustained_hits) + " of them from Sustained Hits";
    }
    return card;
}

DiceCard wound_card(const core::GameState& state, const AttackContext& c, const core::WoundRolls& rolls) {
    DiceCard card{"Wound rolls", attack_purpose(state, c), "", "", "05.02", core::Side::A, {}};
    if (c.attacker) card.roller = side_of(state, *c.attacker, core::Side::A);
    identify(card, core::RollKind::Wound, c.attacker);
    card.need = wound_need(c, rolls.required);
    card.notes = critical_lines(state, c, core::RollKind::Wound);
    append(card.notes, record_lines(state, c, AttackRoll::Wound));  // M153 (D-155)
    card.matchup = attack_matchup(state, c, core::RollKind::Wound);  // D-181 (item 12)
    int wounds = 0;
    int criticals = 0;
    const bool matter = batch_criticals_matter(c, core::RollKind::Wound);  // D-185
    for (const core::WoundRoll& r : rolls.rolls) {
        DieFace d;
        d.value = r.unmodified;
        d.critical = matter && r.outcome == core::WoundOutcome::CriticalWound;
        d.pass = r.outcome != core::WoundOutcome::Fail;
        wounds += d.pass ? 1 : 0;
        criticals += d.critical ? 1 : 0;
        card.dice.push_back(d);
    }
    wounds += rolls.automatic;  // 24.23 (M100): wounds without a die of their own
    card.result = plural(wounds, "wound", "wounds");
    if (criticals > 0) card.result += " (" + std::to_string(criticals) + " critical)";
    if (rolls.automatic > 0) {
        card.result += ", " + std::to_string(rolls.automatic) + " of them automatic (Lethal Hits)";
    }
    if (rolls.rolls.empty()) {
        card.result = rolls.automatic > 0 ? plural(rolls.automatic, "automatic wound", "automatic wounds") +
                                                " (Lethal Hits): no wound roll is made"
                                          : "No hits to roll for";
    }
    return card;
}

// 24.38 (D-072): the re-rolled dice with their new faces. Before the roll the card says which dice are re-rolled (and
// what they were); the result gives each die's old -> new roll and the batch's new totals.
DiceCard reroll_card(const core::GameState& state, const AttackContext& c, const core::event::WoundRollsRerolled& e) {
    DiceCard card{"Wound re-rolls", attack_purpose(state, c), "", "", "24.38", core::Side::A, {}};
    if (c.attacker) card.roller = side_of(state, *c.attacker, core::Side::A);
    // No roll identity (D-096): the card shows only the re-rolled dice, so the window after it can't use it; the window's
    // pop-up shows the batch's dice (window_card).
    const bool matter = batch_criticals_matter(c, core::RollKind::Wound);  // D-185
    card.need = "Need " + std::to_string(e.rolls.required) + "+ to wound ([TWIN-LINKED]: each die re-rolled once, before "
                "modifiers)";
    if (matter) card.need += "; an unmodified 6 is a critical wound";
    const auto outcome = [matter](const core::WoundRoll& r) -> std::string {
        if (r.outcome == core::WoundOutcome::Fail) return "fails";
        // D-185: a 6 whose critical wound changes nothing is reported as a plain wound.
        return matter && r.outcome == core::WoundOutcome::CriticalWound ? "critical wound" : "wounds";
    };
    std::string before;
    std::string after;
    for (const core::WoundReroll& r : e.rerolls) {
        DieFace d;
        d.value = r.after.unmodified;
        d.critical = matter && r.after.outcome == core::WoundOutcome::CriticalWound;
        d.pass = r.after.outcome != core::WoundOutcome::Fail;
        card.dice.push_back(d);
        // D-181 (item 13): the re-rolled dice on their own, no die indices.
        card.rerolled_from.push_back(DieFace{r.before.unmodified, false, false, false});
        card.rerolled_to.push_back(d);
        before += (before.empty() ? "" : ", ") + std::string("a ") + std::to_string(r.before.unmodified);
        after += (after.empty() ? "" : ", ") + std::string("a ") + std::to_string(r.before.unmodified) + " became a " +
                 std::to_string(r.after.unmodified) + " (" + outcome(r.after) + ")";
    }
    card.notes.push_back(EffectLine{"Re-rolling " + before, EffectKind::Info});
    card.result = "Re-rolled " + plural(static_cast<int>(e.rerolls.size()), "die", "dice") + ": " + after + ". Now " +
                  plural(e.rolls.wounds(), "wound", "wounds");
    if (matter && e.rolls.critical_wounds() > 0) card.result += " (" + std::to_string(e.rolls.critical_wounds()) + " critical)";
    card.result += " from " + plural(static_cast<int>(e.rolls.rolls.size()), "wound roll", "wound rolls");
    return card;
}

constexpr const char* kRandomANeed =
    "The number of attacks is random: one roll for each model's weapon; Blast and Rapid Fire bonuses are added after "
    "the roll";

// D-181 (item 18): a random characteristic's roll in plain words: "D6+3: rolled a 3, so 6" ("D3: rolled a 5, which
// counts as 3, so 3").
std::string roll_words(const core::DiceExpr& expr, const core::CharacteristicRoll& roll) {
    if (roll.dice.empty()) return std::to_string(roll.value);  // a fixed A (rolled with a random [RAPID FIRE] X)
    std::string faces;
    for (std::size_t i = 0; i < roll.dice.size(); ++i) {
        const int face = roll.dice[i];
        faces += (i == 0 ? "" : (i + 1 == roll.dice.size() ? " and " : ", ")) + std::string("a ") + std::to_string(face);
        if (expr.sides == 3) faces += " (which counts as " + std::to_string((face + 1) / 2) + ")";
    }
    return core::to_string(expr) + ": rolled " + faces + ", so " + std::to_string(roll.value);
}

// D-069 (04.03): the bonus dice a selection's random A gets after its roll, named by the abilities that give them.
std::string bonus_text(const core::GameState& state, const AttackContext& c, const core::AttackDiceRoll& r) {
    if (r.bonus <= 0) return "";
    std::string names;
    if (r.selection < c.selections.size()) {
        const core::WeaponSelection& sel = c.selections[r.selection];
        if (const core::WeaponProfile* p = selection_profile(state, sel)) {
            const core::AttackType type = c.melee ? core::AttackType::Fighting : core::AttackType::Shooting;
            for (const core::AbilityEffect& e : core::ability_effects(*p, sel, core::AttackContext{type, false})) {
                if (e.extra_attack_dice <= 0) continue;
                if (std::holds_alternative<core::ability::Blast>(e.ability)) names += names.empty() ? "[BLAST]" : " and [BLAST]";
                if (std::holds_alternative<core::ability::RapidFire>(e.ability)) {
                    names += names.empty() ? "[RAPID FIRE]" : " and [RAPID FIRE]";
                }
            }
        }
    }
    // D-181 (item 18): "Blast +2, so 9."
    std::string why = names;
    if (why == "[BLAST]") why = "Blast (+1 for every 5 models in the target)";
    if (why == "[RAPID FIRE]") why = "Rapid Fire (the target is within half range)";
    return ". " + (why.empty() ? std::string("Bonus") : why) + " +" + std::to_string(r.bonus) + ", so " +
           std::to_string(r.total());
}

// D-069 (04.03): the batch's random A, one roll per model and weapon, with the bonus dice added after.
DiceCard attack_dice_card(const core::GameState& state, const AttackContext& c, const core::event::AttackDiceRolled& e) {
    DiceCard card{"Attack dice", attack_purpose(state, c), "", "", "04.03", core::Side::A, {}};
    if (c.attacker) card.roller = side_of(state, *c.attacker, core::Side::A);
    identify(card, core::RollKind::RandomAttacks, c.attacker);
    card.need = kRandomANeed;
    const core::AttackBatch* batch = current_batch(c);
    std::string result;
    for (const core::AttackDiceRoll& r : e.rolls) {
        for (const int face : r.roll.dice) card.dice.push_back(DieFace{face, true, false, true});
        // D-181 (item 18): "Attacks D6+3: rolled a 3, so 6 attacks. Blast +1 ..., so 7."
        std::string line = e.rolls.size() > 1 ? "Model " + std::to_string(r.model.v) + ": attacks " : "Attacks ";
        line += roll_words(r.attacks, r.roll) + (r.roll.value == 1 ? " attack" : " attacks") + bonus_text(state, c, r);
        if (r.rapid_fire) {  // M102 (D-104): a random [RAPID FIRE] X, rolled after the A
            std::optional<core::DiceExpr> x;
            if (r.selection < c.selections.size()) {
                if (const core::WeaponProfile* p = selection_profile(state, c.selections[r.selection])) {
                    for (const core::WeaponAbility& a : p->abilities) {
                        if (const auto* rf = std::get_if<core::ability::RapidFire>(&a); rf != nullptr && rf->random) {
                            x = *rf->random;
                        }
                    }
                }
            }
            line += ". Rapid Fire " + (x ? roll_words(*x, *r.rapid_fire) : std::to_string(r.rapid_fire->value)) +
                    " more, so " + std::to_string(r.total());
        }
        line += ".";
        result += (result.empty() ? "" : " ") + line;
    }
    if (e.rolls.size() > 1 || (batch != nullptr && e.attack_dice != e.rolls.front().total())) {
        result += " " + plural(e.attack_dice, "attack", "attacks") + " in all.";
    }
    card.result = result;
    return card;
}

// D-096 (M95): one attack's random D (D-069), rolled once its model was selected (05.04): one card per Damage roll.
// M102 (D-104): 24.36's random X, one roll per critical hit.
constexpr const char* kSustainedNeed = "One roll of X per critical hit: that many additional hits (24.36)";

DiceCard sustained_hits_card(const core::GameState& state, const AttackContext& c,
                             const core::event::SustainedHitsRolled& e) {
    DiceCard card;
    card.title = "Sustained hits";
    card.purpose = attack_purpose(state, c);
    card.need = kSustainedNeed;
    card.rule = "24.36";
    if (c.attacker) card.roller = side_of(state, *c.attacker, core::Side::A);
    for (const core::CharacteristicRoll& r : e.rolls) {
        for (const int face : r.dice) card.dice.push_back(DieFace{face, true, false, true});
    }
    card.result = std::to_string(e.sustained_hits) + " additional hit" + (e.sustained_hits == 1 ? "" : "s") + " (" +
                  "[SUSTAINED HITS " + core::to_string(e.x) + "])";
    card.roll = core::RollKind::SustainedHits;
    if (c.attacker) card.unit = *c.attacker;
    return card;
}

// M102 (D-104): a melee weapon's random A, rolled before its targets are selected (04.02).
constexpr const char* kMeleeANeed = "Each model's random A, rolled before it selects its targets (04.02, D-104)";

DiceCard melee_attacks_card(const core::GameState& state, const core::event::MeleeAttacksRolled& e) {
    DiceCard card;
    card.title = "Attack dice";
    card.purpose = unit_name(state, e.unit) + " fighting";
    card.need = kMeleeANeed;
    card.rule = "04.02";
    card.roller = side_of(state, e.unit, core::Side::A);
    int total = 0;
    for (const core::MeleeRandomAttacks& r : e.rolls) {
        if (!r.roll) continue;
        for (const int face : r.roll->dice) card.dice.push_back(DieFace{face, true, false, true});
        total += r.roll->value;
    }
    card.result = std::to_string(total) + " attacks in all (" + std::to_string(e.rolls.size()) + " weapon" +
                  (e.rolls.size() == 1 ? "" : "s") + ")";
    card.roll = core::RollKind::MeleeAttacks;
    card.unit = e.unit;
    return card;
}

DiceCard damage_roll_card(const core::GameState& state, const AttackContext& c, const core::event::DamageRolled& e) {
    DiceCard card{roll_label(core::RollKind::Damage), attack_purpose(state, c), damage_need(c), "", "05.04",
                  side_of(state, e.attacker, core::Side::A), {}};
    identify(card, core::RollKind::Damage, e.attacker);
    card.notes = record_lines(state, c, AttackRoll::Damage);  // M153 (D-155)
    card.matchup = attack_matchup(state, c, core::RollKind::Damage);  // D-181 (item 12)
    for (const int face : e.roll.dice) card.dice.push_back(DieFace{face, true, false, true});
    std::string line = characteristic_roll_text(e.damage, e.roll);
    line = line.substr(line.find("-> ") + 3);  // "4+1 = 5"
    card.result = line + " damage to model " + std::to_string(e.model.v);
    return card;
}

DiceCard save_card(const core::GameState& state, const AttackContext& c, core::UnitId target,
                   const std::vector<int>& rolls) {
    DiceCard card{"Save rolls", "", "", "", "05.03", core::Side::A, {}};
    card.roller = side_of(state, target, c.attacker ? other(side_of(state, *c.attacker, core::Side::A)) : core::Side::B);
    identify(card, core::RollKind::Save, target);  // 05.03: the defender's roll, for its own unit
    card.purpose = save_purpose(state, c, target);
    const int ap = armour_penetration(c);
    const core::AllocationGroup* group = c.groups.empty() ? nullptr : &c.groups.front();
    card.need = save_need(c);
    card.notes = record_lines(state, c, AttackRoll::Save);  // M153 (D-155)
    card.matchup = attack_matchup(state, c, core::RollKind::Save);  // D-181 (item 12)
    int saved = 0;
    for (const int r : rolls) {
        DieFace d;
        d.value = r;
        d.pass = group != nullptr && core::check_save_roll(r, *group, ap).outcome == core::SaveOutcome::AttackFails;
        saved += d.pass ? 1 : 0;
        card.dice.push_back(d);
    }
    const int failed = static_cast<int>(rolls.size()) - saved;
    card.result = plural(saved, "save", "saves") + " made, " + std::to_string(failed) + " failed";
    if (rolls.empty()) card.result = "No wounds to roll saves for";
    return card;
}

// D-158 (playtest feedback item 2): the secondary card drawn, face up: its name and its words, no dice.
DiceCard secondary_drawn_card(const core::GameState& state, const core::event::SecondaryMissionDrawn& e) {
    DiceCard card;
    card.title = "Secondary mission drawn";
    card.purpose = state.side(e.side).name + " draws a card from their secondary mission deck";
    card.result = e.card;
    card.rule = "D-129";
    card.roller = e.side;
    card.roll = core::RollKind::SecondaryDraw;
    card.card_draw = true;
    if (const core::SecondaryCard* sc = core::find_secondary_card(state, e.card)) {
        for (std::string& line : secondary_card_lines(*sc, core::SecondaryMode::Tactical, state.battle_rounds)) {
            card.notes.push_back(EffectLine{std::move(line), EffectKind::Info});
        }
    }
    return card;
}

std::vector<DieFace> two_dice(const core::TwoD6& roll, bool pass, bool neutral) {
    return {DieFace{roll.dice[0], pass, false, neutral}, DieFace{roll.dice[1], pass, false, neutral}};
}

// The cards for the roll events in log entries [from, log.size()), with `c` the attack context at the log's end.
std::vector<DiceCard> scan(const core::GameState& state, const std::vector<LogEntry>& log, std::size_t from,
                           AttackContext& c) {
    std::vector<DiceCard> cards;
    for (std::size_t i = 0; i < log.size(); ++i) {
        const bool show = i >= from;
        for (const core::GameEvent& event : log[i].events) {
            const auto handle = [&](const auto& e, const auto& self) -> void {
                    (void)self;  // used by some event types only (MSVC C4100 for the others)
                    using T = std::decay_t<decltype(e)>;
                    if constexpr (std::is_same_v<T, ev::ShootingStarted>) {
                        c.selections = e.selections;
                        c.melee = false;
                        c.shooting_type = e.type;
                    } else if constexpr (std::is_same_v<T, ev::MeleeAttacksDeclared>) {
                        c.selections = e.selections;
                        c.melee = true;
                    } else if constexpr (std::is_same_v<T, ev::AttackBatchesGathered>) {
                        c.attacker = e.attacker;
                        c.batches = e.batches;
                        c.context = e.context;
                        c.batch.reset();
                        c.groups.clear();
                        c.attacking = true;
                    } else if constexpr (std::is_same_v<T, ev::AttacksRetargeted>) {
                        // 04.03.03 (D-093): the new batches are appended; the moved selections have new targets.
                        c.batches.resize(std::max(c.batches.size(), e.first_batch));
                        c.batches.erase(c.batches.begin() + static_cast<std::ptrdiff_t>(e.first_batch), c.batches.end());
                        c.batches.insert(c.batches.end(), e.batches.begin(), e.batches.end());
                        for (std::size_t k = 0; k < e.retargets.size() && k < e.selections.size(); ++k) {
                            if (e.retargets[k].selection < c.selections.size()) {
                                c.selections[e.retargets[k].selection] = e.selections[k];
                            }
                        }
                    } else if constexpr (std::is_same_v<T, ev::MoveStarted>) {
                        c.attacking = false;
                    } else if constexpr (std::is_same_v<T, ev::AttackBatchSelected>) {
                        c.attacker = e.attacker;
                        c.batch = e.batch;
                        c.groups.clear();
                    } else if constexpr (std::is_same_v<T, ev::AllocationOrderDeclared>) {
                        c.groups = e.groups;
                    } else if constexpr (std::is_same_v<T, ev::HitRollsMade>) {
                        c.batch = e.batch;
                        if (show) cards.push_back(hit_card(state, c, e.rolls));
                    } else if constexpr (std::is_same_v<T, ev::WoundRollsMade>) {
                        c.batch = e.batch;
                        if (show) cards.push_back(wound_card(state, c, e.rolls));
                    } else if constexpr (std::is_same_v<T, ev::WoundRollsRerolled>) {
                        c.batch = e.batch;
                        // D-053: "Keep" re-rolls nothing, so it has no card (the log says so).
                        if (show && !e.rerolls.empty()) cards.push_back(reroll_card(state, c, e));
                    } else if constexpr (std::is_same_v<T, ev::SaveRollsMade>) {
                        if (show) cards.push_back(save_card(state, c, e.target, e.rolls));
                    } else if constexpr (std::is_same_v<T, ev::AttackDiceRolled>) {
                        // D-069: the batch is now gathered; its hit card counts the rolled dice.
                        c.batch = e.batch;
                        if (e.batch < c.batches.size()) {
                            c.batches[e.batch].attack_dice = e.attack_dice;
                            c.batches[e.batch].random_attacks.clear();
                        }
                        if (show) cards.push_back(attack_dice_card(state, c, e));
                    } else if constexpr (std::is_same_v<T, ev::DamageRolled>) {
                        if (show) cards.push_back(damage_roll_card(state, c, e));  // D-096: one card per roll
                    } else if constexpr (std::is_same_v<T, ev::SustainedHitsRolled>) {
                        c.batch = e.batch;  // M102 (D-104)
                        if (show) cards.push_back(sustained_hits_card(state, c, e));
                    } else if constexpr (std::is_same_v<T, ev::MeleeAttacksRolled>) {
                        if (show) cards.push_back(melee_attacks_card(state, e));  // M102 (D-104)
                    } else if constexpr (std::is_same_v<T, ev::RollOffRolled>) {
                        if (!show) return;
                        // D-181 (item 1): each side's roll-off die, then (below) who won.
                        const bool roles = e.purpose == core::RollOffPurpose::Roles;
                        DiceCard card{"Roll-off", std::string(roles ? "Who decides the Attacker" : "Who takes the first turn"),
                                      "The highest roll wins; on a tie both roll again", "", "01.05.05", e.side,
                                      {DieFace{e.roll, true, false, true}}};
                        card.result = state.side(e.side).name + " rolled a " + std::to_string(e.roll);
                        card.roll = core::RollKind::RollOff;
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::RollOffResolved>) {
                        if (!show) return;
                        const bool roles = e.purpose == core::RollOffPurpose::Roles;
                        const std::string a = state.side(core::Side::A).name;
                        const std::string b = state.side(core::Side::B).name;
                        DiceCard card{"Roll-off result", std::string(roles ? "Who decides the Attacker" : "Who takes the first turn"),
                                      a + " rolled a " + std::to_string(e.rolls[0]) + ", " + b + " rolled a " +
                                          std::to_string(e.rolls[1]) + ".",
                                      "", "01.05.05", e.winner.value_or(core::Side::A), {}};
                        if (e.winner) {
                            const std::string w = state.side(*e.winner).name;
                            card.result = w + (roles ? " won and chooses who is the Attacker." : " won and takes the first turn.");
                            card.verdict = true;
                            card.verdict_text = "Winner: " + w;  // D-281 ("Space Marines wins" before)
                        } else {
                            card.result = "A tie: both roll again.";
                            card.verdict = false;
                            card.verdict_text = "Tie: roll again";
                        }
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::SecondaryMissionDrawn>) {
                        if (show) cards.push_back(secondary_drawn_card(state, e));  // D-158
                    } else if constexpr (std::is_same_v<T, ev::AdvanceRolled>) {
                        // D-045: a kept roll (D-005) was not rolled again, so there is nothing to roll.
                        if (!show || e.reused) return;
                        DiceCard card{"Advance roll", unit_name(state, e.unit) + " advancing",
                                      "Add the roll to the unit's Move this phase", "", "09.06",
                                      side_of(state, e.unit, core::Side::A), {DieFace{e.roll, true, false, true}}};
                        card.result = "+" + std::to_string(e.roll) + "\" to Move" +
                                      (e.reused ? " (the roll from earlier this phase)" : "");
                        identify(card, core::RollKind::Advance, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::ChargeRolled>) {
                        if (!show) return;
                        DiceCard card{"Charge roll", unit_name(state, e.unit) + " charging",
                                      charge_need(state, e.unit, e.skies_distance.has_value()), "",
                                      "11.02", side_of(state, e.unit, core::Side::A),
                                      two_dice(e.roll, true, true)};
                        card.result = std::to_string(e.roll.total()) + "\" charge";
                        if (e.capped) {  // M96 (D-097): 15.11 Into the Fray
                            card.result = std::to_string(e.roll.total()) + ", Into the Fray: a " +
                                          std::to_string(*e.capped) + "\" charge (15.11)";
                        }
                        if (e.skies_distance) {  // M113 (D-115): 21.03, taking to the skies
                            card.result = std::to_string(e.roll.total()) + ", taking to the skies: a " +
                                          std::to_string(*e.skies_distance) + "\" charge (21.03)";
                        }
                        if (e.eligible_targets.empty()) card.result += ": no unit can be reached";
                        card.notes = charge_record_lines(state, e.unit, e.eligible_targets);  // M153 (D-155)
                        identify(card, core::RollKind::Charge, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::HazardRollsMade>) {
                        if (!show) return;
                        // 24.15: after a unit's attacks with [HAZARDOUS] weapons; otherwise 09.07's Desperate Escape.
                        const bool hazardous = c.attacking && c.attacker == e.unit;
                        DiceCard card{"Hazard rolls",
                                      unit_name(state, e.unit) +
                                          (hazardous ? " after its attacks ([HAZARDOUS] weapons)" : std::string()),
                                      "Each 1-2 fails", "", hazardous ? "24.15" : "06.03",
                                      side_of(state, e.unit, core::Side::A), {}};
                        for (const int r : e.rolls.rolls) card.dice.push_back(DieFace{r, r > 2, false, false});
                        card.result = plural(e.rolls.failures, "failure", "failures") + ": " +
                                      plural(e.rolls.mortal_wounds, "mortal wound", "mortal wounds");
                        identify(card, core::RollKind::Hazard, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::BattleShockRolled>) {
                        if (!show) return;
                        const core::LeadershipRoll& l = e.roll.leadership;
                        DiceCard card{"Battle-shock roll", unit_name(state, e.unit),
                                      std::string(l.third_die ? "3D6" : "2D6") + ": need " + std::to_string(l.target) +
                                          "+ to pass",
                                      "", "01.07", side_of(state, e.unit, core::Side::A),
                                      two_dice(l.roll, l.success, false)};
                        if (l.third_die) card.dice.push_back(DieFace{*l.third_die, l.success, false, false});  // D-148
                        card.result = std::to_string(l.total()) + ": " +
                                      (l.success ? "passed" : (e.roll.becomes_battle_shocked ? "battle-shocked" : "failed"));
                        card.roll = core::RollKind::BattleShock;
                        card.unit = e.unit;
                        card.notes = battle_shock_record_lines(state, e.unit);  // M153 (D-155)
                        card.verdict = l.success;  // D-181 (item 21)
                        card.verdict_text = l.success ? "Passed" : (e.roll.becomes_battle_shocked ? "Failed: battle-shocked"
                                                                                                  : "Failed");
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::BattleShockPassedAutomatically>) {
                        if (!show) return;
                        // 15.04 (D-096): Insane Bravery: the test is passed with no dice (01.05.01).
                        DiceCard card{"Battle-shock roll", unit_name(state, e.unit),
                                      "Insane Bravery: the test is passed automatically, with no dice rolled",
                                      "Passed automatically (Insane Bravery)", "15.04",
                                      side_of(state, e.unit, core::Side::A), {}};
                        card.roll = core::RollKind::BattleShock;
                        card.unit = e.unit;
                        card.verdict = true;  // D-181 (item 21)
                        card.verdict_text = "Passed";
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::StratagemDiceRolled>) {
                        if (!show) return;
                        // D-099 (M97): 15.05 Explosives' six D6 (each 4+ a mortal wound on the enemy unit), or 15.06
                        // Crushing Impact's T D6 (each 5+ one on the enemy unit, each 1 one on the unit, at most 6 each).
                        const bool explosives = e.stratagem == core::Stratagem::Explosives;
                        const std::string unit = unit_name(state, e.unit);
                        const std::string enemy = unit_name(state, e.enemy);
                        DiceCard card{explosives ? "Explosives dice" : "Crushing Impact dice",
                                      explosives ? unit + "'s Explosives at " + enemy
                                                 : unit + "'s Crushing Impact on " + enemy,
                                      explosives ? "Each 4+ is 1 mortal wound on " + enemy
                                                 : "Each 5+ is 1 mortal wound on " + enemy + ", each 1 is 1 on " + unit +
                                                       " (at most 6 each)",
                                      "", std::string(core::stratagem_rule(e.stratagem)),
                                      side_of(state, e.unit, core::Side::A), {}};
                        const int success = explosives ? core::kExplosivesSuccess : core::kCrushingImpactSuccess;
                        for (const int r : e.dice) {
                            // A Crushing Impact 1 is a failure (it wounds the unit); a 2 to 4 does nothing.
                            const bool neutral = !explosives && r != core::kCrushingImpactFailure && r < success;
                            card.dice.push_back(DieFace{r, r >= success, false, neutral});
                        }
                        card.result = plural(e.enemy_mortal_wounds, "mortal wound", "mortal wounds") + " on " + enemy;
                        if (!explosives) {
                            card.result += ", " + plural(e.unit_mortal_wounds, "mortal wound", "mortal wounds") + " on " +
                                           unit;
                        }
                        identify(card, explosives ? core::RollKind::Explosives : core::RollKind::CrushingImpact, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::FeelNoPainRolled>) {
                        if (!show) return;
                        // M104 (D-106): 24.12, one D6 per wound the model would lose; each X+ is not lost.
                        const std::string who = e.model ? "Model " + std::to_string(e.model->v) + " of " +
                                                              unit_name(state, e.unit)
                                                        : "The mortal wounds on " + unit_name(state, e.unit);
                        DiceCard card{roll_label(core::RollKind::FeelNoPain), who,
                                      "Each " + std::to_string(e.x) + "+ is a wound not lost (Feel No Pain " +
                                          std::to_string(e.x) + "+)",
                                      "", "24.12", side_of(state, e.unit, core::Side::A), {}};
                        int kept = 0;
                        for (const int r : e.dice) {
                            card.dice.push_back(DieFace{r, r >= e.x, false, false});
                            kept += r >= e.x ? 1 : 0;
                        }
                        card.result = plural(kept, "wound", "wounds") + " not lost, " +
                                      plural(static_cast<int>(e.dice.size()) - kept, "wound", "wounds") + " lost";
                        identify(card, core::RollKind::FeelNoPain, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::DeadlyDemiseRolled>) {
                        if (!show) return;
                        // M104 (D-106): 24.08's D6 for a destroyed model: on a 6, each unit within 6" suffers X.
                        DiceCard card{roll_label(core::RollKind::DeadlyDemise),
                                      "Model " + std::to_string(e.model.v) + " of " + unit_name(state, e.unit) +
                                          " is destroyed",
                                      "On a " + std::to_string(e.need) + (e.need < 6 ? "+" : "") +
                                          ", each unit within 6\" suffers its Deadly Demise mortal wounds",
                                      "",
                                      "24.08", side_of(state, e.unit, core::Side::A),
                                      {DieFace{e.roll, e.roll >= e.need, false, false}}};  // M204 (D-234): a rule's N+
                        if (e.roll < e.need) {
                            card.result = "No deadly demise";
                        } else if (e.units.empty()) {
                            card.result = "A deadly demise, but no unit is within 6\"";
                        } else {
                            std::string names;
                            for (const core::UnitId u : e.units) names += (names.empty() ? "" : ", ") + unit_name(state, u);
                            card.result = "A deadly demise: " + names;
                        }
                        identify(card, core::RollKind::DeadlyDemise, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::FightOnDeathRolled>) {
                        if (!show) return;
                        // M151 (D-153): app 05.04.05's D6 for a model destroyed under a fight-on-death rule.
                        DiceCard card{roll_label(core::RollKind::FightOnDeath),
                                      e.rule + ": model " + std::to_string(e.model.v) + " of " + unit_name(state, e.unit) +
                                          " is destroyed",
                                      "On a " + std::to_string(e.on) +
                                          (e.shoots ? "+ it shoots before it is removed"  // M204 (D-234)
                                                    : "+ it fights with its unit before it is removed"),
                                      "", "05.04.05", side_of(state, e.unit, core::Side::A),
                                      {DieFace{e.roll, e.stays, false, false}}};
                        card.result = !e.stays ? "It is removed" : e.shoots ? "It shoots before it is removed" : "It fights before it is removed";
                        identify(card, core::RollKind::FightOnDeath, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::DeadlyDemiseWoundsRolled>) {
                        if (!show) return;
                        // M104 (D-106): 24.08's random X, rolled separately for each unit within 6".
                        DiceCard card{roll_label(core::RollKind::DeadlyDemiseWounds),
                                      "Deadly Demise " + core::to_string(e.x) + " of " + unit_name(state, e.unit),
                                      "One roll of " + core::to_string(e.x) + " per unit within 6\": its mortal wounds",
                                      "", "24.08", side_of(state, e.unit, core::Side::A), {}};
                        std::string result;
                        for (std::size_t r = 0; r < e.rolls.size(); ++r) {
                            for (const int face : e.rolls[r].dice) card.dice.push_back(DieFace{face, true, false, true});
                            if (r < e.units.size()) {
                                result += (result.empty() ? "" : ", ") + unit_name(state, e.units[r]) + " " +
                                          plural(e.rolls[r].value, "mortal wound", "mortal wounds");
                            }
                        }
                        card.result = result;
                        identify(card, core::RollKind::DeadlyDemiseWounds, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::RuleTestTaken>) {
                        if (!show) return;
                        // M148 (D-150): a record's Leadership or Battle-shock test (app 01.06.01, 01.07.02), the unit's
                        // player's roll, its modifier as part of the roll.
                        const core::LeadershipRoll& l = e.roll;
                        DiceCard card{e.battle_shock ? "Battle-shock test" : "Leadership test",
                                      unit_name(state, e.unit) + ": " + e.rule,
                                      std::string(l.third_die ? "3D6" : "2D6") +
                                          (l.modifier != 0 ? (l.modifier > 0 ? " +" : " ") + std::to_string(l.modifier)
                                                           : std::string()) +
                                          ": need " + std::to_string(l.target) + "+ to pass",
                                      "", e.battle_shock ? "01.07" : "01.06", side_of(state, e.unit, core::Side::A),
                                      two_dice(l.roll, l.success, false)};
                        if (l.third_die) card.dice.push_back(DieFace{*l.third_die, l.success, false, false});
                        card.result = std::to_string(l.total()) + ": " +
                                      (l.success ? "passed" : (e.becomes_battle_shocked ? "battle-shocked" : "failed"));
                        // M153 (D-155): its modifier's source (the rule taking the test) and the records' Ld / 3D6.
                        if (l.modifier != 0) {
                            card.notes.push_back(EffectLine{e.rule + ": " + (l.modifier > 0 ? "+" : "") +
                                                                std::to_string(l.modifier) + " to the test",
                                                            EffectKind::Active});
                        }
                        append(card.notes, battle_shock_record_lines(state, e.unit, e.battle_shock));
                        identify(card, core::RollKind::RuleTest, e.unit);
                        card.verdict = l.success;  // D-181 (item 21)
                        card.verdict_text = l.success ? "Passed" : (e.becomes_battle_shocked ? "Failed: battle-shocked"
                                                                                             : "Failed");
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::RuleDiceRolled>) {
                        if (!show) return;
                        if (e.move_in > 0) {
                            // M150 (D-152): a move step's D6: the maximum distance of the rule's Normal move (app 03.01.04).
                            DiceCard card{roll_label(core::RollKind::RuleRoll),
                                          e.rule + (e.unit ? ": " + unit_name(state, *e.unit) : std::string()),
                                          "D6: the Normal move's maximum distance", "", "03.01.04", e.side, {}};
                            for (const int face : e.dice) card.dice.push_back(DieFace{face, true, false, true});
                            card.result = "Up to " + std::to_string(e.move_in) + "\"";
                            identify(card, core::RollKind::RuleRoll, e.unit);
                            cards.push_back(card);
                            return;
                        }
                        if (e.row || e.heal > 0) {
                            // M149 (D-151): a table's D6 (its row) or a heal's roll (the wounds, or the models).
                            DiceCard card{roll_label(core::RollKind::RuleRoll),
                                          e.rule + (e.unit ? ": " + unit_name(state, *e.unit) : std::string()),
                                          e.row ? std::string("One D6 on the rule's table")
                                                : std::string(e.return_models ? "Up to that many destroyed models return"
                                                                              : "The wounds the unit heals"),
                                          "", e.row ? "D-151" : (e.return_models ? "01.02.03" : "02.02.04"), e.side, {}};
                            for (const int face : e.dice) card.dice.push_back(DieFace{face, true, false, true});
                            card.result = e.row ? "Row " + std::to_string(*e.row + 1)
                                                : (e.return_models ? "Up to " + plural(e.heal, "model", "models")
                                                                   : plural(e.heal, "wound", "wounds"));
                            identify(card, core::RollKind::RuleRoll, e.unit);
                            cards.push_back(card);
                            return;
                        }
                        // M148 (D-150): a record's D6 (its success on `on`+) or its mortal wounds' roll (06.02).
                        const bool d6 = e.on > 0;
                        DiceCard card{roll_label(d6 ? core::RollKind::RuleRoll : core::RollKind::RuleMortalWounds),
                                      d6 ? e.rule
                                         : e.rule + ": mortal wounds" +
                                               (e.unit ? " on " + unit_name(state, *e.unit) : std::string()),
                                      d6 ? "On a " + std::to_string(e.on) + "+ the rule takes effect"
                                         : std::string("The number of mortal wounds"),
                                      "", d6 ? "D-150" : "06.02", e.side, {}};
                        for (const int face : e.dice) card.dice.push_back(DieFace{face, !d6 || face >= e.on, false, !d6});
                        card.result = d6 ? (e.success ? "Succeeds" : "Fails")
                                         : plural(e.mortal_wounds, "mortal wound", "mortal wounds");
                        if (d6) {  // D-181 (item 21)
                            card.verdict = e.success;
                            card.verdict_text = e.success ? "Succeeds" : "Fails";
                        }
                        identify(card, d6 ? core::RollKind::RuleRoll : core::RollKind::RuleMortalWounds, e.unit);
                        cards.push_back(card);
                    } else if constexpr (std::is_same_v<T, ev::DiceRerolled>) {
                        // 15.02 (D-096): the roll's card again, from the rebuilt roll event (which also updates the
                        // attack context, as the first roll did).
                        const std::size_t before = cards.size();
                        std::visit([&](const auto& roll) { self(roll, self); }, e.result);
                        if (show && cards.size() > before) mark_reroll(cards.back(), e);
                    } else if constexpr (std::is_same_v<T, ev::RollChangedByRule>) {
                        // M147 (D-149): as a Command Re-roll's card.
                        const std::size_t before = cards.size();
                        std::visit([&](const auto& roll) { self(roll, self); }, e.result);
                        if (show && cards.size() > before) mark_rule_change(state, cards.back(), e);
                    }
            };
            std::visit([&](const auto& e) { handle(e, handle); }, event);
        }
    }
    return cards;
}

}  // namespace

std::vector<DiceCard> dice_cards(const core::GameState& state, const std::vector<LogEntry>& log,
                                 std::size_t from) {
    AttackContext c;
    return scan(state, log, from, c);
}

namespace {

// The face-down card of roll `info` (pending now, or the one a BeforeRoll window comes before), `rule` its rule.
DiceCard prompt_card(const core::GameState& state, const std::vector<LogEntry>& log, const core::RollDiceInfo* info,
                     std::string rule) {
    AttackContext c;
    (void)scan(state, log, log.size(), c);
    if (state.flow.attack) {
        // The batch the roll is for (the log names a batch with a random A only once it is gathered).
        const core::AttackFlow& f = *state.flow.attack;
        c.attacker = f.attacker;
        // M153 (D-155): with army rules on, a game loaded mid-attack (no log of its declarations) still names the
        // records' modifiers: the flow's own selections and context.
        // M169 (D-176, the user's answer 9 of 2026-12-14): a game loaded mid-attack has no log of its declarations, so
        // the flow says whether the attacks are a fight: "fighting", not "shooting" (the log would say), with army rules
        // off too.
        const bool unlogged = c.selections.empty();
        if (unlogged) c.melee = f.context.type == core::AttackType::Fighting;
        if (unlogged && core::records_in_play(state)) {
            c.selections = f.selections;
            c.context = f.context;
        }
        if (f.rolling) c.batch = f.rolling->batch;
        if (f.current) c.batch = f.current->batch;
        if (c.batch && *c.batch < f.batches.size()) {
            c.batches.resize(std::max(c.batches.size(), f.batches.size()));
            c.batches[*c.batch] = f.batches[*c.batch];
        }
    }
    DiceCard card;
    card.title = roll_label(info->roll);
    card.rule = std::move(rule);
    card.roller = info->roller;
    card.roll = info->roll;
    card.unit = info->unit;
    for (int i = 0; i < info->dice; ++i) card.dice.push_back(DieFace{0, false, false, true});  // face down
    const std::string unit = unit_name(state, info->unit);
    const std::string need = info->need ? std::to_string(*info->need) + "+" : std::string();
    switch (info->roll) {
        case core::RollKind::Advance:
            card.purpose = unit + " advancing";
            card.need = "Add the roll to the unit's Move this phase";
            break;
        case core::RollKind::Charge: {
            card.purpose = unit + " charging";
            card.need = charge_need(state, info->unit);
            // M153 (D-155): the records' modifiers for the enemy units it could charge.
            std::vector<core::UnitId> enemies;
            for (const core::Unit& u : state.units) {
                if (u.side != info->roller) enemies.push_back(u.id);
            }
            card.notes = charge_record_lines(state, info->unit, enemies);
            break;
        }
        case core::RollKind::BattleShock:
            card.purpose = unit;
            card.need = std::to_string(info->dice) + "D6: need " + need + " to pass";  // M153: 3D6 with Synapse (D-148)
            card.notes = battle_shock_record_lines(state, info->unit);  // M153 (D-155)
            break;
        case core::RollKind::Hazard:
            card.purpose = unit + (state.flow.attack ? " after its attacks ([HAZARDOUS] weapons)" : std::string());
            card.need = "Each 1-2 fails";
            break;
        case core::RollKind::RandomAttacks:
            card.purpose = attack_purpose(state, c);
            card.need = kRandomANeed;
            break;
        case core::RollKind::Hit:
            card.purpose = attack_purpose(state, c);
            card.need = hit_need(c);
            card.notes = critical_lines(state, c, info->roll);
            append(card.notes, attack_notes(state, c));
            card.matchup = attack_matchup(state, c, info->roll);  // D-181 (item 12)
            break;
        case core::RollKind::Wound:
            card.purpose = attack_purpose(state, c);
            card.need = wound_need(c, info->need.value_or(0));
            // D-190 part 27: 24.23's automatic wounds are made before the wound rolls, so the card says so before them.
            if (const int made = state.flow.attack ? state.flow.attack->automatic_wounds : 0; made > 0) {
                card.notes.push_back({plural(made, "automatic wound", "automatic wounds") +
                                          " already, from critical hits (Lethal Hits)", EffectKind::Active});
            }
            append(card.notes, critical_lines(state, c, info->roll));
            append(card.notes, record_lines(state, c, AttackRoll::Wound));  // M153 (D-155)
            card.matchup = attack_matchup(state, c, info->roll);  // D-181 (item 12)
            break;
        case core::RollKind::Save:
            card.purpose = save_purpose(state, c, info->unit);
            card.need = save_need(c);
            card.notes = record_lines(state, c, AttackRoll::Save);  // M153 (D-155)
            card.matchup = attack_matchup(state, c, info->roll);  // D-181 (item 12)
            break;
        case core::RollKind::Damage:
            card.purpose = attack_purpose(state, c);
            card.need = damage_need(c);
            card.notes = record_lines(state, c, AttackRoll::Damage);  // M153 (D-155)
            card.matchup = attack_matchup(state, c, info->roll);  // D-181 (item 12)
            break;
        case core::RollKind::SustainedHits:  // M102 (D-104)
            card.purpose = attack_purpose(state, c);
            card.need = kSustainedNeed;
            break;
        case core::RollKind::MeleeAttacks:  // M102 (D-104)
            card.purpose = unit + " fighting";
            card.need = kMeleeANeed;
            break;
        case core::RollKind::Explosives: {
            // D-099 (M97): 15.05's six D6 at the enemy unit selected.
            const std::string enemy = info->target ? unit_name(state, *info->target) : std::string("the enemy unit");
            card.purpose = unit + "'s Explosives at " + enemy;
            card.need = std::to_string(info->dice) + " dice: each " + need + " is 1 mortal wound on " + enemy;
            break;
        }
        case core::RollKind::CrushingImpact: {
            // D-099: 15.06's D6 per T of the model selected: 5+s on the enemy unit, 1s on the unit, at most 6 each.
            const std::string enemy = info->target ? unit_name(state, *info->target) : std::string("the enemy unit");
            card.purpose = unit + "'s Crushing Impact on " + enemy;
            card.need = std::to_string(info->dice) + " dice (T): each " + need + " is 1 mortal wound on " + enemy +
                        ", each 1 is 1 on " + unit + " (at most 6 each)";
            break;
        }
        case core::RollKind::FeelNoPain:  // M104 (D-106): 24.12
            card.purpose = info->model ? "Model " + std::to_string(info->model->v) + " of " + unit
                                       : "The mortal wounds on " + unit;
            card.need = "One D6 per wound it would lose: each " + need + " is not lost (Feel No Pain " + need + ")";
            break;
        case core::RollKind::DeadlyDemise:  // M104 (D-106): 24.08
            card.purpose = (info->model ? "Model " + std::to_string(info->model->v) + " of " : std::string()) + unit +
                           " is destroyed";
            card.need = "On a " + std::to_string(info->need.value_or(6)) + (info->need.value_or(6) < 6 ? "+" : "") +  // M204 (D-234): a rule's N+
                        ", each unit within 6\" suffers its Deadly Demise mortal wounds";
            break;
        case core::RollKind::DeadlyDemiseWounds:  // M104 (D-106): 24.08's random X
            card.purpose = "Deadly Demise " + info->expression + " of " + unit;
            card.need = "One roll of " + info->expression + " per unit within 6\": its mortal wounds";
            break;
        case core::RollKind::Surge:  // M113 (D-115): 21.02's distance
            card.purpose = unit + " surging";
            card.need = info->expression + ": how far the surge move can go (towards the surge target)";
            break;
        case core::RollKind::Mobile:  // M115 (D-117): 24.35
            card.purpose = info->rule.empty()
                               ? unit + " gained MOBILE for its move (Super-Heavy Walker)"
                               : unit + " moved through a taller terrain feature (" + info->rule + ")";  // M160 (D-166)
            card.need = "On a 1 the unit is battle-shocked";
            break;
        case core::RollKind::RollOff:  // M126 (D-128): app 01.05.05
            card.purpose = state.flow.stage == core::Stage::DetermineFirstTurn
                               ? "Roll-off: the winner takes the first turn"
                               : "Roll-off: the winner decides who is the Attacker";
            card.need = "The highest roll wins; on a tie both roll again";
            break;
        case core::RollKind::SecondaryDraw: {  // M127 (D-129); D-158: shown as a draw, not dice
            card.dice.clear();
            card.card_draw = true;
            const core::SecondaryHand* hand = core::secondary_hand(state, info->roller);
            const std::size_t left = hand != nullptr ? hand->deck.size() : 0;
            card.purpose = state.side(info->roller).name + " draws a card from their secondary mission deck (" +
                           plural(static_cast<int>(left), "card", "cards") + " left)";
            card.need = "The card is drawn at random";
            break;
        }
        case core::RollKind::Reroll: {  // M147 (D-149): the records' re-rolls of 1s (app 01.05.02)
            std::string rules;
            for (const std::string& r : info->reroll_rules) rules += (rules.empty() ? "" : ", ") + r;
            // D-181 (item 13): the rule, its text and the dice it re-rolls (their 1s shown), no die indices.
            card.title = (rules.empty() ? std::string("A rule") : rules) + ": re-roll the 1s";
            card.purpose = (info->rerolling ? roll_label(*info->rerolling) : std::string("The roll")) + " of " + unit;
            card.need = std::string(info->dice == 1 ? "This die" : "These " + std::to_string(info->dice) + " dice") +
                        " rolled a 1 and " + (info->dice == 1 ? "is" : "are") +
                        " re-rolled. A die is never re-rolled more than once.";
            if (info->reroll_rules.size() == 1) {
                card.rule_name = info->reroll_rules.front();
                card.rule_text = rule_text_of(state, info->reroll_rules.front());
            }
            for (int i = 0; i < info->dice; ++i) card.rerolled_from.push_back(DieFace{1, false, false, false});
            break;
        }
        case core::RollKind::RuleTest:  // M148 (D-150): app 01.06.01 / 01.07.02
            card.title = info->battle_shock_test ? "Battle-shock test" : "Leadership test";
            card.notes = battle_shock_record_lines(state, info->unit, info->battle_shock_test);  // M153 (D-155)
            card.purpose = unit + ": " + info->rule;
            card.need = info->expression + ": need " + need + " to pass (after its modifiers)" +
                        (info->battle_shock_test ? "; failed: battle-shocked" : "; failed: the rule's mortal wounds");
            break;
        case core::RollKind::RuleMortalWounds:  // M148 (D-150): 06.02
            card.purpose = info->rule + ": mortal wounds on " + unit;
            card.need = info->expression + ": the number of mortal wounds";
            break;
        case core::RollKind::RuleRoll:  // M148 (D-150)
            card.purpose = info->rule;
            card.need = "One D6: on a " + need + " the rule takes effect";
            if (const core::RecordStep* step = running_step(state)) {  // M149 (D-151)
                if (const auto* h = std::get_if<core::RecordHeal>(step)) {
                    card.purpose = info->rule + ": " + unit;
                    card.need = info->expression + (h->return_models
                                                        ? ": up to that many destroyed models return (app 01.02.03)"
                                                        : ": the wounds the unit heals (app 02.02.04)");
                } else if (const auto* t = std::get_if<core::RecordRollStep>(step); t != nullptr && !t->table.empty()) {
                    card.need = "One D6 on its table: " + table_text(t->table);
                } else if (std::holds_alternative<core::RecordMoveStep>(*step)) {  // M150 (D-152)
                    card.purpose = info->rule + ": " + unit;
                    card.need = info->expression + ": the maximum distance of its Normal move (app 03.01.04)";
                }
            }
            break;
        case core::RollKind::FightOnDeath:  // M151 (D-153): app 05.04.05
            card.purpose = info->rule + ": " + (info->model ? "model " + std::to_string(info->model->v) + " of " : std::string()) +
                           unit + " is destroyed";
            // M182a (D-201, M183's check): a rule "with_unit" (M175, D-191) keeps the model with its unit, which is not
            // made to fight next; it is removed once its unit has fought or at the end of the phase.
            if (!state.flow.fights_on_death.empty() && state.flow.fights_on_death.front().shoot) {  // M204 (D-234)
                card.need = "One D6: on a " + need + " it is not removed yet: it can shoot now that the attacking unit's "
                            "attacks are resolved, and is then removed";
            } else if (!state.flow.fights_on_death.empty() && state.flow.fights_on_death.front().with_unit) {
                card.need = "One D6: on a " + need + " it is not removed yet: it can fight when its unit fights, and is "
                            "removed once its unit has fought or at the end of the phase";
            } else {
                card.need = "One D6: on a " + need + " it is not removed yet and fights with its unit after the attacking unit";
            }
            break;
        case core::RollKind::FightMove:  // M181 (D-198): DEVOUT PUSH, Tactical Focus, Singular Will
            card.purpose = info->rule + ": " + unit + "'s move distance";
            card.need = info->expression + ": the distance in inches it can move instead of 3\"";
            break;
        case core::RollKind::SetBackUp: {  // M168b (D-175): Chirurgeon, Delightful Agonies
            card.purpose = info->rule + ": " + (info->model ? "model " + std::to_string(info->model->v) + " of " : std::string()) +
                           unit + " was destroyed";
            std::string wounds = "its full wounds";
            if (!state.flow.set_back_ups.empty()) {  // M176 (D-192): N wounds; M204 (D-234): D3
                const core::SetBackUpEntry& s = state.flow.set_back_ups.front();
                if (s.wounds_dice) {
                    wounds = core::to_string(*s.wounds_dice) + " wounds (rolled with it)";
                } else if (s.wounds != 0) {
                    wounds = std::to_string(s.wounds) + (s.wounds == 1 ? " wound" : " wounds");
                }
            }
            card.need = "One D6: on a " + need + " it is set back up with " + wounds +
                        ", as close as possible to where it was destroyed";
            break;
        }
    }
    return card;
}

}  // namespace

std::optional<DiceCard> roll_prompt(const core::GameState& state, const std::vector<LogEntry>& log) {
    const std::optional<core::RollDiceInfo> info = core::roll_dice_info(state);
    if (!info) return std::nullopt;
    return prompt_card(state, log, &*info, std::string(core::decision_rule(state, *state.pending)));
}

std::optional<DiceCard> window_prompt(const core::GameState& state, const std::vector<LogEntry>& log) {
    const std::optional<core::WindowInfo> w = core::window_info(state);
    if (!w || w->timing != core::WindowTiming::BeforeRoll || !w->next_roll) return std::nullopt;
    const core::PendingDecision roll{w->next_roll->roller, core::decision::RollDice{w->next_roll->roll, w->next_roll->unit}};
    return prompt_card(state, log, &*w->next_roll, std::string(core::decision_rule(state, roll)));
}

std::optional<DiceCard> window_card(const core::GameState& state, const std::vector<LogEntry>& log) {
    const std::optional<core::WindowInfo> w = core::window_info(state);
    if (!w || !w->result) return std::nullopt;
    AttackContext c;
    (void)scan(state, log, log.size(), c);  // the attack's context at the log's end
    const core::GameEvent roll = std::visit([](const auto& e) { return core::GameEvent{e}; }, *w->result);
    const std::vector<LogEntry> one{LogEntry{"", {roll}}};
    std::vector<DiceCard> cards = scan(state, one, 0, c);
    if (cards.empty()) return std::nullopt;
    return cards.back();
}

RollBoxSpot roll_box_spot(float area_x, float area_y, float area_w, float board_x, float board_w, float min_w,
                          float max_w, float margin) {
    // The strips beside the board, each cut to the visible area: a board panned partly or wholly out of view leaves
    // only what is on screen (a strip past the area's edge is no room at all).
    const float area_r = area_x + area_w;
    const float left_end = std::clamp(board_x, area_x, area_r);
    const float right_start = std::clamp(board_x + board_w, area_x, area_r);
    const float left = left_end - area_x - 2.0f * margin;
    const float right = area_r - right_start - 2.0f * margin;
    RollBoxSpot spot;
    spot.y = area_y + margin;
    if (std::max(left, right) >= min_w) {
        spot.beside_board = true;
        if (left >= right) {
            spot.width = std::min(left, max_w);
            spot.x = left_end - margin - spot.width;
        } else {
            spot.width = std::min(right, max_w);
            spot.x = right_start + margin;
        }
        return spot;
    }
    spot.x = area_x + margin;
    spot.width = min_w;
    return spot;
}

std::vector<DiceCard> drop_empty_steps(std::vector<DiceCard> cards) {
    std::erase_if(cards, [](const DiceCard& card) {
        if (!card.dice.empty() || card.verdict) return false;
        return (card.roll == core::RollKind::Wound && card.result == "No hits to roll for") ||
               (card.roll == core::RollKind::Save && card.result == "No wounds to roll saves for");
    });
    return cards;
}

namespace {
thread_local const PlayerNames* t_names = nullptr;  // D-185: the innermost open scope
}  // namespace

PlayerNames::PlayerNames(const core::GameState& now, const core::GameState* start)
    : PlayerNames([p = &now] { return p; }, [start] { return start; }) {}

PlayerNames::PlayerNames(Source now, Source start) : now_(std::move(now)), start_(std::move(start)), outer_(t_names) {
    t_names = this;
}

PlayerNames::~PlayerNames() { t_names = outer_; }

std::string name_ids(std::string_view text, const core::GameState& now, const core::GameState* start) {
    const auto is_digit = [](char ch) { return ch >= '0' && ch <= '9'; };
    const auto is_word = [&](char ch) {
        return is_digit(ch) || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch == '-';
    };
    const auto unit_name_of = [&](std::uint32_t v) -> std::optional<std::string> {
        for (const core::GameState* s : {&now, start}) {
            if (s != nullptr && unit_style(*s, core::UnitId{v})) return unit_player_name(*s, core::UnitId{v});
        }
        return std::nullopt;
    };
    // A model of a unit anywhere: on the battlefield, not yet set up, in strategic reserves or embarked (a unit's
    // set-up reasons and a Firing Deck's model name them too; core::find_model reads the battlefield only).
    const auto model_in = [](const core::GameState& s, core::ModelId id) -> const core::Model* {
        const auto in = [&](const core::Unit& u) { return core::find_model(u, id); };
        for (const std::vector<core::Unit>* list : {&s.units, &s.undeployed, &s.reserves}) {
            for (const core::Unit& u : *list) {
                if (const core::Model* m = in(u)) return m;
            }
        }
        for (const core::EmbarkedUnit& e : s.embarked) {
            if (const core::Model* m = in(e.unit)) return m;
        }
        return nullptr;
    };
    const auto model_name_of = [&](std::uint32_t v) -> std::optional<std::string> {
        for (const core::GameState* s : {&now, start}) {
            if (s == nullptr) continue;
            if (const core::Model* m = model_in(*s, core::ModelId{v}); m != nullptr && !m->type_name.empty()) {
                return m->type_name;
            }
        }
        return std::nullopt;
    };
    // The id named at `i` ("unit 11"), and the length it replaces; nullopt when `i` starts none we can name.
    const auto named_at = [&](std::size_t i, std::string_view out) -> std::optional<std::pair<std::string, std::size_t>> {
        if (i > 0 && is_word(text[i - 1])) return std::nullopt;
        for (const std::string_view word : {"unit ", "Unit ", "model ", "Model "}) {
            if (text.substr(i, word.size()) != word) continue;
            std::size_t j = i + word.size();
            std::uint32_t v = 0;
            while (j < text.size() && is_digit(text[j]) && v < 100000000u) {
                v = v * 10u + static_cast<std::uint32_t>(text[j++] - '0');
            }
            if (j == i + word.size() || (j < text.size() && is_word(text[j]) && text[j] != '-')) return std::nullopt;
            const bool model = word[0] == 'm' || word[0] == 'M';
            const std::optional<std::string> name = model ? model_name_of(v) : unit_name_of(v);
            if (!name) return std::nullopt;
            // Mid-sentence a model reads "the Havoc w/ lascannon"; at the start of a line or sentence the type alone.
            const bool lead = word[0] == 'M' || out.empty();
            return std::pair{(model && !lead ? "the " : "") + *name, j - i};
        }
        return std::nullopt;
    };
    std::string out;
    std::size_t i = 0;
    while (i < text.size()) {
        if (const auto named = named_at(i, out)) {
            out += named->first;
            i += named->second;
        } else {
            out += text[i++];
        }
    }
    return out;
}

std::string plain_text(std::string_view text) {
    std::string stripped = plain_text_codes(text);
    // An arrow is written "->" in the log and the cards, and shown as one (D-190 part 23).
    for (std::size_t at = 0; (at = stripped.find("->", at)) != std::string::npos; at += 3) stripped.replace(at, 2, "\u2192");
    if (t_names == nullptr || !t_names->now_) return stripped;
    const core::GameState* now = t_names->now_();
    if (now == nullptr) return stripped;
    return name_ids(stripped, *now, t_names->start_ ? t_names->start_() : nullptr);
}

std::string sentence(std::string text) {
    if (!text.empty() && text.front() >= 'a' && text.front() <= 'z') text.front() = static_cast<char>(text.front() - 'a' + 'A');
    return text;
}

std::string plain_text_codes(std::string_view text) {
    // Look A (D-190, part 4): the Rules Appendix's tag ("[Appendix: Destroyed] ", the log's rule of an event) goes too.
    std::string untagged;
    for (std::size_t at = 0;;) {
        const std::size_t open = text.find("[Appendix", at);
        const std::size_t close = open == std::string_view::npos ? open : text.find(']', open);
        if (close == std::string_view::npos) {
            untagged += text.substr(at);
            break;
        }
        untagged += text.substr(at, open - at);
        at = close + 1;
        if (at < text.size() && text[at] == ' ') ++at;
    }
    if (untagged.size() != text.size()) return plain_text_codes(untagged);
    // A code: "05.01", "05.04.05", "D-069". Removed: "(code)", "(code, code)", ", code" inside brackets, "[code] ", and
    // a trailing " code" right before ")" (", D-011)"). D-185: also "app 05.01", "FAQ Q57" and "M77".
    const auto is_digit = [](char ch) { return ch >= '0' && ch <= '9'; };
    const auto code_at = [&](std::string_view t, std::size_t i) -> std::size_t {  // the code's length at i, or 0
        if (i + 4 <= t.size() && t.substr(i, 4) == "app ") {
            if (i + 4 < t.size() && is_digit(t[i + 4])) {
                std::size_t n = 4;
                while (i + n < t.size() && (is_digit(t[i + n]) || t[i + n] == '.')) ++n;
                if (t[i + n - 1] == '.') --n;  // a sentence's full stop
                return n;
            }
            return 0;
        }
        if (i + 6 <= t.size() && t.substr(i, 5) == "FAQ Q" && is_digit(t[i + 5])) {
            std::size_t n = 5;
            while (i + n < t.size() && is_digit(t[i + n])) ++n;
            return n;
        }
        if (i + 2 <= t.size() && t[i] == 'M' && is_digit(t[i + 1]) && (i == 0 || t[i - 1] == '(' || t[i - 1] == ' ')) {
            std::size_t n = 1;
            while (i + n < t.size() && is_digit(t[i + n])) ++n;
            if (i + n < t.size() && t[i + n] == 'b') ++n;  // "M168b"
            if (i + n < t.size() && (t[i + n] == ')' || t[i + n] == ',' || t[i + n] == ':' || t[i + n] == ';')) return n;
            return 0;
        }
        if (i + 5 <= t.size() && t[i] == 'D' && t[i + 1] == '-' && is_digit(t[i + 2]) && is_digit(t[i + 3]) &&
            is_digit(t[i + 4])) {
            return 5;
        }
        if (i + 5 <= t.size() && is_digit(t[i]) && is_digit(t[i + 1]) && t[i + 2] == '.' && is_digit(t[i + 3]) &&
            is_digit(t[i + 4])) {
            std::size_t n = 5;
            while (i + n + 3 <= t.size() && t[i + n] == '.' && is_digit(t[i + n + 1]) && is_digit(t[i + n + 2])) n += 3;
            if (i + n < t.size() && is_digit(t[i + n])) return 0;
            return n;
        }
        return 0;
    };
    std::string out;
    std::size_t i = 0;
    // A leading citation, the engine's reason form: "10.02: ", "D-152: ", "25.04 (D-154): ".
    if (const std::size_t n = code_at(text, 0); n > 0) {
        std::size_t j = n;
        if (j + 2 < text.size() && text[j] == ' ' && text[j + 1] == '(') {
            const std::size_t m = code_at(text, j + 2);
            j = (m > 0 && j + 2 + m < text.size() && text[j + 2 + m] == ')') ? j + 3 + m : 0;
        }
        if (j > 0 && j + 1 < text.size() && text[j] == ':' && text[j + 1] == ' ') i = j + 2;
    }
    while (i < text.size()) {
        // "(code[, code]...)" or "[code] ": a group of codes only.
        if (text[i] == '(' || text[i] == '[') {
            const char close = text[i] == '(' ? ')' : ']';
            std::size_t j = i + 1;
            bool any = false;
            while (true) {
                const std::size_t n = code_at(text, j);
                if (n == 0) break;
                any = true;
                j += n;
                if (j + 1 < text.size() && (text[j] == ',' || text[j] == ';') && text[j + 1] == ' ') {
                    j += 2;
                    continue;
                }
                if (j + 4 < text.size() && text.substr(j, 5) == " and ") {
                    j += 5;
                    continue;
                }
                break;
            }
            if (any && j < text.size() && text[j] == close) {
                while (!out.empty() && out.back() == ' ') out.pop_back();
                i = j + 1;
                if (close == ']' && i < text.size() && text[i] == ' ' && out.empty()) ++i;  // "[24.38] Wound ..."
                continue;
            }
        }
        // ", code" or "; code" or " code" right before ")" (part of a longer bracket: "(psychic, 22.03)").
        if ((text[i] == ',' || text[i] == ';' || text[i] == ' ') && i + 1 < text.size()) {
            std::size_t j = i + 1;
            if (text[i] != ' ' && j < text.size() && text[j] == ' ') ++j;
            const std::size_t n = code_at(text, j);
            if (n > 0 && j + n < text.size() && text[j + n] == ')' && !out.empty() && out.back() != '(') {
                i = j + n;
                continue;
            }
        }
        out += text[i];
        ++i;
    }
    return out;
}

bool is_window_card(const core::GameState& state, const DiceCard& card) {
    const std::optional<core::WindowInfo> w = core::window_info(state);
    return w && w->timing == core::WindowTiming::AfterRoll && card.roll == w->roll && card.unit == w->unit &&
           card.roller == w->side;
}

}  // namespace wh40k::client
