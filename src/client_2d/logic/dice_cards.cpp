#include "dice_cards.hpp"

#include <algorithm>
#include <optional>
#include <type_traits>
#include <variant>

#include "army_rules_view.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/secondaries.hpp"
#include "core/dice/modifiers.hpp"
#include "core/engine/engine.hpp"
#include "core/engine/events.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/stratagem_effects.hpp"
#include "core/state/rule_record.hpp"
#include "core/state/triggered_rules.hpp"
#include "core/state/queries.hpp"
#include "action_text.hpp"
#include "card_text.hpp"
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
    for (EffectLine& line : effect_lines(*p, sels, c.context, shooting,
                                         state.find_unit(batch->target))) {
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

// What the batch's hit rolls need (05.01).
std::string hit_need(const AttackContext& c) {
    const core::AttackBatch* batch = current_batch(c);
    if (batch == nullptr) return "";
    if (!batch->profile.skill) return "Hits automatically (Torrent)";
    // M96 (D-097): 15.09 snap shooting: only an unmodified 6, whatever the BS and the modifiers, and not critical.
    if (batch->profile.snap_shooting) return "Need 6 to hit (snap shooting, 15.09): an unmodified 6, not a critical hit";
    std::string need = "Need " + std::to_string(*batch->profile.skill) + "+ to hit";
    // D-011: the modifier applied is the capped net (D-073: 10.06 and 17.03 can make it -2).
    const int net = batch->profile.hit_modifier;
    const int applied = core::cap_hit_wound_modifier(net);
    if (applied != 0) {
        need += " (modifier " + std::string(applied > 0 ? "+" : "") + std::to_string(applied);
        if (applied != net) need += ", capped from " + std::to_string(net) + ", D-011";
        need += ")";
    }
    return need + "; an unmodified 6 is a critical hit";
}

// What the batch's wound rolls need (05.02), given the required result.
std::string wound_need(const AttackContext& c, int required) {
    std::string need = "Need " + std::to_string(required) + "+ to wound; an unmodified 6 is a critical wound";
    if (const core::AttackBatch* batch = current_batch(c); batch != nullptr && core::twin_linked(batch->profile)) {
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
std::string save_purpose(const core::GameState& state, const AttackContext& c, core::UnitId target) {
    std::string purpose = unit_name(state, target) + " saving";
    if (c.attacker) purpose += " against " + unit_name(state, *c.attacker);
    return purpose;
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

// D-096: the card of a Command Re-roll (15.02): the roll's own card built from its new dice, the re-rolled die (each
// die of a charge roll, re-rolled in full) marked, with its old and new faces.
// M147 (D-149): the card of a record's re-roll or roll change: the roll's own card from its new dice, the dice changed
// marked.
void mark_rule_change(DiceCard& card, const core::event::RollChangedByRule& e) {
    std::string rules;
    for (const std::string& r : e.rules) rules += (rules.empty() ? "" : ", ") + r;
    card.title = (rules.empty() ? std::string("A rule") : rules) + ": " + card.title;
    card.rule = e.set_to ? "01.05.08" : "01.05.02";
    std::string change;
    for (const std::size_t d : e.dice) {
        if (d < card.dice.size()) card.dice[d].rerolled = true;
        if (d < e.before.size() && d < e.after.size()) {
            change += (change.empty() ? "" : ", ") + std::string("die ") + std::to_string(d + 1) + ": " +
                      std::to_string(e.before[d]) + " -> " + std::to_string(e.after[d]);
        }
    }
    if (!change.empty()) card.result = (e.set_to ? "Set " : "Re-rolled ") + change + ". " + card.result;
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
        if (*e.die < card.dice.size()) card.dice[*e.die].rerolled = true;
        if (*e.die < e.before.size() && *e.die < e.after.size()) {
            change = "Re-rolled die " + std::to_string(*e.die + 1) + ": " + std::to_string(e.before[*e.die]) + " -> " +
                     std::to_string(e.after[*e.die]);
        }
    } else {
        for (DieFace& d : card.dice) d.rerolled = true;
        change = "Re-rolled: " + faces(e.before) + " -> " + faces(e.after);
    }
    if (!change.empty()) card.result = change + ". " + card.result;
}

DiceCard hit_card(const core::GameState& state, const AttackContext& c, const core::HitRolls& rolls) {
    DiceCard card{"Hit rolls", attack_purpose(state, c), "", "", "05.01", core::Side::A, {}, attack_notes(state, c)};
    if (c.attacker) card.roller = side_of(state, *c.attacker, core::Side::A);
    identify(card, core::RollKind::Hit, c.attacker);
    card.need = hit_need(c);
    int hits = 0;
    int criticals = 0;
    for (const core::HitRoll& r : rolls.rolls) {
        DieFace d;
        d.value = r.unmodified.value_or(0);
        d.critical = r.outcome == core::HitOutcome::CriticalHit;
        d.pass = r.outcome != core::HitOutcome::Fail;
        hits += d.pass ? 1 : 0;
        criticals += d.critical ? 1 : 0;
        card.dice.push_back(d);
    }
    hits += rolls.sustained_hits;  // 24.36: hits without a die of their own
    card.result = plural(hits, "hit", "hits");
    if (criticals > 0) card.result += " (" + std::to_string(criticals) + " critical)";
    if (rolls.sustained_hits > 0) {
        card.result += ", " + std::to_string(rolls.sustained_hits) + " of them from Sustained Hits";
        card.need += "; Sustained Hits: each critical hit scores extra hits";
    }
    return card;
}

DiceCard wound_card(const core::GameState& state, const AttackContext& c, const core::WoundRolls& rolls) {
    DiceCard card{"Wound rolls", attack_purpose(state, c), "", "", "05.02", core::Side::A, {}};
    if (c.attacker) card.roller = side_of(state, *c.attacker, core::Side::A);
    identify(card, core::RollKind::Wound, c.attacker);
    card.need = wound_need(c, rolls.required);
    card.notes = record_lines(state, c, AttackRoll::Wound);  // M153 (D-155)
    int wounds = 0;
    int criticals = 0;
    for (const core::WoundRoll& r : rolls.rolls) {
        DieFace d;
        d.value = r.unmodified;
        d.critical = r.outcome == core::WoundOutcome::CriticalWound;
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
        card.need += "; Lethal Hits: each critical hit wounds without a roll";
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
    card.need = "Need " + std::to_string(e.rolls.required) +
                "+ to wound ([TWIN-LINKED]: each die re-rolled once, before modifiers); an unmodified 6 is a critical "
                "wound";
    const auto outcome = [](const core::WoundRoll& r) -> std::string {
        if (r.outcome == core::WoundOutcome::CriticalWound) return "critical wound";
        return r.outcome == core::WoundOutcome::Wound ? "wounds" : "fails";
    };
    std::string before;
    std::string after;
    for (const core::WoundReroll& r : e.rerolls) {
        DieFace d;
        d.value = r.after.unmodified;
        d.critical = r.after.outcome == core::WoundOutcome::CriticalWound;
        d.pass = r.after.outcome != core::WoundOutcome::Fail;
        card.dice.push_back(d);
        const std::string die = "die " + std::to_string(r.index + 1);
        before += (before.empty() ? "" : ", ") + die + " (a " + std::to_string(r.before.unmodified) + ")";
        after += (after.empty() ? "" : ", ") + die + ": " + std::to_string(r.before.unmodified) + " -> " +
                 std::to_string(r.after.unmodified) + " (" + outcome(r.after) + ")";
    }
    card.notes.push_back(EffectLine{"Re-rolling " + before, EffectKind::Info});
    card.result = after + ". Now " + plural(e.rolls.wounds(), "wound", "wounds");
    if (e.rolls.critical_wounds() > 0) card.result += " (" + std::to_string(e.rolls.critical_wounds()) + " critical)";
    card.result += " from " + plural(static_cast<int>(e.rolls.rolls.size()), "wound roll", "wound rolls");
    card.result[0] = static_cast<char>(card.result[0] - 'a' + 'A');  // "Die 2: ..."
    return card;
}

constexpr const char* kRandomANeed =
    "Random A: rolled for each model and weapon (D-069); [BLAST] and [RAPID FIRE] dice are added after the roll";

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
    return ", +" + std::to_string(r.bonus) + (names.empty() ? std::string() : " " + names) + " = " +
           std::to_string(r.total());
}

// D-069 (04.03): the batch's random A, one roll per model and weapon, with the bonus dice added after.
DiceCard attack_dice_card(const core::GameState& state, const AttackContext& c, const core::event::AttackDiceRolled& e) {
    DiceCard card{"Attack dice", attack_purpose(state, c), "", "", "04.03", core::Side::A, {}};
    if (c.attacker) card.roller = side_of(state, *c.attacker, core::Side::A);
    identify(card, core::RollKind::RandomAttacks, c.attacker);
    card.need = kRandomANeed;
    const core::AttackBatch* batch = current_batch(c);
    const std::string weapon = batch != nullptr ? weapon_name(state, c, *batch) : std::string();
    std::string result;
    for (const core::AttackDiceRoll& r : e.rolls) {
        for (const int face : r.roll.dice) card.dice.push_back(DieFace{face, true, false, true});
        std::string line = e.rolls.size() > 1 ? "Model " + std::to_string(r.model.v) : weapon;
        if (line.empty()) line = "Model " + std::to_string(r.model.v);
        line += ": " + characteristic_roll_text(r.attacks, r.roll) + bonus_text(state, c, r);
        result += (result.empty() ? "" : "; ") + line;
    }
    if (e.rolls.size() > 1 || (batch != nullptr && e.attack_dice != e.rolls.front().total())) {
        result += ". " + plural(e.attack_dice, "attack die", "attack dice") + " in all";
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
                                      "2D6: how far the charge can move (it must end in engagement range)", "",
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
                                      "On a 6, each unit within 6\" suffers its Deadly Demise mortal wounds", "",
                                      "24.08", side_of(state, e.unit, core::Side::A),
                                      {DieFace{e.roll, e.roll >= 6, false, false}}};
                        if (e.roll < 6) {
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
                                      "On a " + std::to_string(e.on) + "+ it fights with its unit before it is removed",
                                      "", "05.04.05", side_of(state, e.unit, core::Side::A),
                                      {DieFace{e.roll, e.stays, false, false}}};
                        card.result = e.stays ? "It fights before it is removed" : "It is removed";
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
                        if (show && cards.size() > before) mark_rule_change(cards.back(), e);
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
            card.need = "2D6: how far the charge can move (it must end in engagement range)";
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
            card.notes = attack_notes(state, c);
            break;
        case core::RollKind::Wound:
            card.purpose = attack_purpose(state, c);
            card.need = wound_need(c, info->need.value_or(0));
            card.notes = record_lines(state, c, AttackRoll::Wound);  // M153 (D-155)
            break;
        case core::RollKind::Save:
            card.purpose = save_purpose(state, c, info->unit);
            card.need = save_need(c);
            card.notes = record_lines(state, c, AttackRoll::Save);  // M153 (D-155)
            break;
        case core::RollKind::Damage:
            card.purpose = attack_purpose(state, c);
            card.need = damage_need(c);
            card.notes = record_lines(state, c, AttackRoll::Damage);  // M153 (D-155)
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
            card.need = "On a 6, each unit within 6\" suffers its Deadly Demise mortal wounds";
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
            std::string dice;
            for (const std::size_t d : info->reroll_dice) dice += (dice.empty() ? "" : ", ") + std::to_string(d + 1);
            card.purpose = (info->rerolling ? roll_label(*info->rerolling) : std::string("The roll")) + " of " + unit +
                           ": " + (rules.empty() ? std::string("a rule") : rules);
            card.need = "Re-roll " + plural(info->dice, "die", "dice") + " (" + dice +
                        "): a 1 is re-rolled, never more than once";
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
            card.need = "One D6: on a " + need + " it is not removed yet and fights with its unit after the attacking unit";
            break;
        case core::RollKind::SetBackUp:  // M168b (D-175): Chirurgeon, Delightful Agonies
            card.purpose = info->rule + ": " + (info->model ? "model " + std::to_string(info->model->v) + " of " : std::string()) +
                           unit + " was destroyed";
            card.need = "One D6: on a " + need + " it is set back up with its full wounds, as close as possible to where " +
                        "it was destroyed";
            break;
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

bool is_window_card(const core::GameState& state, const DiceCard& card) {
    const std::optional<core::WindowInfo> w = core::window_info(state);
    return w && w->timing == core::WindowTiming::AfterRoll && card.roll == w->roll && card.unit == w->unit &&
           card.roller == w->side;
}

}  // namespace wh40k::client
