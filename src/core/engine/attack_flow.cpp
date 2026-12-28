#include "core/engine/attack_flow.hpp"

#include <algorithm>
#include <span>
#include <stdexcept>
#include <utility>
#include <string>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/state/mission_pack.hpp"
#include "core/state/transports.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/attack_sequence.hpp"
#include "core/rules/attacks.hpp"
#include "core/rules/core_abilities.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/mortal_wounds.hpp"
#include "core/rules/random_characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/surging.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core {

namespace detail {

namespace {

const AttackFlow& flow_of(const GameState& state) {
    if (!state.flow.attack) {
        throw std::logic_error("attack flow: no attack in progress");
    }
    return *state.flow.attack;
}

AttackFlow& flow_of(GameState& state) {
    if (!state.flow.attack) {
        throw std::logic_error("attack flow: no attack in progress");
    }
    return *state.flow.attack;
}

const Unit& unit_ref(const GameState& state, UnitId id) {
    const Unit* u = state.find_unit(id);
    if (u == nullptr) {
        throw std::logic_error("attack flow: unknown " + unit_label(id));
    }
    return *u;
}

Unit& unit_ref(GameState& state, UnitId id) {
    Unit* u = state.find_unit(id);
    if (u == nullptr) {
        throw std::logic_error("attack flow: unknown " + unit_label(id));
    }
    return *u;
}

// 04.03.03 (D-093, M92; was D-012): a batch whose target is no longer on the battlefield can't be resolved against it.
bool target_gone(const GameState& state, const AttackBatch& batch) {
    const Unit* u = state.find_unit(batch.target);
    return u == nullptr || is_destroyed(*u);
}

bool has_lost_batches(const GameState& state, const AttackFlow& f) {
    for (std::size_t i = 0; i < f.batches.size(); ++i) {
        if (!f.batch_done[i] && target_gone(state, f.batches[i])) {
            return true;
        }
    }
    return false;
}

// 04.03.03 (D-093): the selections in batches whose target is gone, in selection order.
std::vector<std::size_t> lost_selections(const GameState& state, const AttackFlow& f) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < f.batches.size(); ++i) {
        if (f.batch_done[i] || !target_gone(state, f.batches[i])) continue;
        out.insert(out.end(), f.batches[i].selections.begin(), f.batches[i].selections.end());
    }
    std::sort(out.begin(), out.end());
    return out;
}

// 04.03.03 (D-093): the eligible new targets for selection `index`, in unit order. Shooting: every enemy unit the
// model could select with that weapon and profile now, with the unit's shooting type (04.02, 06.01, 10.04-10.06,
// 17.03, 24.07: shot_problems). Fighting: the enemy units the model is engaged with (04.02 While Fighting).
std::vector<UnitId> retarget_options(const GameState& state, const AttackFlow& f, std::size_t index) {
    // D-097 (the user's ruling): 15.09 snap shooting targets one enemy unit, so 04.03.03 gives it no new target.
    if (f.context.snap_shooting) return {};
    std::vector<UnitId> out;
    const WeaponSelection& sel = f.selections[index];
    if (sel.no_target) return out;  // M210 (D-240): a Plasma Warhead selects no target, so no new one either
    const Unit& unit = unit_ref(state, f.attacker);
    const Model* model = find_model(unit, sel.attacker);
    if (model == nullptr) return out;
    // M168b (D-175, Codex review): a target a rule forbids for the rest of the phase (Formless Horror) is none.
    const auto forbidden = [&unit](UnitId id) {
        return std::find(unit.phase_flags.cannot_target.begin(), unit.phase_flags.cannot_target.end(), id) !=
               unit.phase_flags.cannot_target.end();
    };
    if (f.context.type == AttackType::Fighting) {
        // M203 (D-233, ST3; Codex on PR 204): a new target an "only_target" block allows for this profile (ENGINE OF
        // WRATH's attacks stay on their unit once it is destroyed).
        const WeaponProfile* profile =
            records_in_play(state) && sel.weapon_index < model->weapons.size() &&
                    sel.profile_index < model->weapons[sel.weapon_index].profiles.size()
                ? &model->weapons[sel.weapon_index].profiles[sel.profile_index]
                : nullptr;
        for (const UnitId id : enemy_units_engaged_with_model(state, unit, *model, model->position)) {
            const Unit* t = state.find_unit(id);
            if (t == nullptr || is_destroyed(*t) || forbidden(id)) continue;
            if (profile != nullptr && melee_only_target_reason(state, unit, *model, *profile, id)) continue;
            out.push_back(id);
        }
        return out;
    }
    // M168b (D-175, Codex review): a rule's shooting targets only its enemy unit (Guns Blazing), so it gets no other.
    std::optional<UnitId> only;
    if (state.flow.rule_shooter && state.flow.rule_shooter->unit == f.attacker && !state.flow.rule_shooter->any_target) {
        only = state.flow.rule_shooter->target;  // M203 (D-233): not a rule's shooting at any target, nor M204's (D-234) shoot on death
    }
    for (const Unit& t : state.units) {
        if (t.side == unit.side || is_destroyed(t)) continue;
        if (only && t.id != *only) continue;
        const ShotDeclaration shot{sel.attacker, sel.weapon_index, sel.profile_index, t.id};
        if (shot_problems(state, unit, f.shooting_type, std::span<const ShotDeclaration>(&shot, 1)).empty()) {
            out.push_back(t.id);
        }
    }
    return out;
}

bool any_retarget_option(const GameState& state, const AttackFlow& f) {
    for (const std::size_t i : lost_selections(state, f)) {
        if (!retarget_options(state, f, i).empty()) return true;
    }
    return false;
}

// 04.03.03 (D-093): `old` with its new target, the Select Targets facts recorded now (24.05, 24.30, 10.06, 17.03,
// 13.08), as a fresh selection would record them. A melee selection keeps its declared attacks (04.02 splitting) and its
// rolled A (D-104).
WeaponSelection retargeted(const GameState& state, const AttackFlow& f, const WeaponSelection& old, UnitId target) {
    if (f.context.type == AttackType::Fighting) {
        WeaponSelection sel = select_weapon_target(state, old.attacker, old.weapon_index, old.profile_index, target,
                                                   old.declared_attacks);
        sel.rolled_attacks = old.rolled_attacks;  // M102 (D-104): and its A, rolled before Select Targets
        return sel;
    }
    const ShotDeclaration shot{old.attacker, old.weapon_index, old.profile_index, target};
    return make_weapon_selections(state, unit_ref(state, f.attacker), f.shooting_type,
                                  std::span<const ShotDeclaration>(&shot, 1))
        .front();
}

// 04.03: the batches the attacker may resolve next. All batches against the current target are
// resolved before another enemy unit is selected.
std::vector<std::size_t> batch_options(const GameState& state, const AttackFlow& f) {
    std::vector<std::size_t> same_target;
    std::vector<std::size_t> all;
    std::vector<std::size_t> own;  // M210 (D-240): a Plasma Warhead's attacks at the attacking unit itself
    for (std::size_t i = 0; i < f.batches.size(); ++i) {
        if (f.batch_done[i] || target_gone(state, f.batches[i])) {
            continue;
        }
        if (f.batches[i].target == f.attacker) {
            own.push_back(i);
            continue;
        }
        all.push_back(i);
        if (f.current_target && f.batches[i].target == *f.current_target) {
            same_target.push_back(i);
        }
    }
    // M210 (D-240): the attacking unit last, once its attacks at every other unit are resolved (own decision; 25
    // Destroyed: a model destroyed by an attack goes only after the attacking unit's attacks).
    if (all.empty()) return own;
    return same_target.empty() ? all : same_target;
}

// 05.04.01 with 24.28 (M101, D-103): the batch's groups in the declared allocation order, the group selected for a
// [PRECISION] attack first.
std::vector<AllocationGroup> allocation_groups(const BatchInProgress& b) {
    return with_precision_group_first(order_groups(b.groups, *b.order), b.precision);
}

const BatchInProgress& current_batch(const AttackFlow& f) {
    if (!f.current) {
        throw std::logic_error("attack flow: no batch in progress");
    }
    return *f.current;
}

// D-013 / D-051: does any 05.04 save roll inflict damage, so that a model must be selected? The defender is
// asked whenever one does, even when the selection is forced (D-051: no model takes damage without the
// player picking it). Run 05.04 on a copy of the target to find out. D-069: a random D takes its stand-in (its
// maximum), so no dice are rolled; any stand-in gives the same answer.
bool casualty_decision_needed(const GameState& state, const AttackFlow& f) {
    const BatchInProgress& b = current_batch(f);
    const AttackBatch& batch = f.batches[b.batch];
    Unit copy = unit_ref(state, batch.target);
    const ModelChooser first = [](const Unit&, std::span<const ModelId> options) { return options.front(); };
    const InflictDamageResult r =
        inflict_damage(copy, allocation_groups(b), *b.save_rolls, batch.profile, first, false, damage_stand_in,
                       feel_no_pain_stand_in, {}, record_damage_adjust(state));  // D-106: any Feel No Pain rolls give the same answer
    return std::any_of(r.steps.begin(), r.steps.end(), [](const SaveStep& s) { return s.damage.has_value(); });
}

// M168b (D-175, Codex review): the moment "when ... suffers a mortal wound" before a batch's critical wounds inflict their
// mortal wounds (24.10), as before any other effect's (mortal_wounds_moment): Catalytic Biofortification's window.
void mortal_wounds_window(GameState& state, UnitId target) {
    if (!records_in_play(state) || !trigger_in_play(state, RecordTrigger::SuffersMortalWounds)) return;
    Trigger t;
    t.kind = RecordTrigger::SuffersMortalWounds;
    t.unit = target;
    (void)open_moment_window(state, t);
}

// After batch `index`'s wound rolls (05.02), and any re-rolls of them (24.38): the batch is done if nothing wounded,
// otherwise 05.03 starts.
// The batch's 05.03 starts with these attacks: its groups created now; the order and the save rolls follow.
void start_pool(GameState& state, std::size_t index, const WoundSplit& split) {
    AttackFlow& f = flow_of(state);
    const Unit& target = unit_ref(state, f.batches[index].target);
    // M161 (D-167, G3): with the Sv and InSv against the batch's type of attacks.
    const WeaponKind kind = f.context.type == AttackType::Fighting ? WeaponKind::Melee : WeaponKind::Ranged;
    // M174 (D-187, SV1): and whether they are Psychic Attacks (22.03), and the attacking model (the batch's first).
    const std::vector<std::size_t>& selections = f.batches[index].selections;
    const SaveAgainst against = selections.empty() ? SaveAgainst{kind, false, {}, {}}
                                                   : save_against(state, f.attacker, f.selections[selections.front()],
                                                                  f.batches[index].profile, kind);
    BatchInProgress b{index, split.saves, create_allocation_groups(state, target, against), std::nullopt, std::nullopt};
    b.devastating = split.devastating;
    b.mortal = split.saves == 0;  // no normal damage to resolve first: straight to the mortal wounds (06.02)
    f.current = std::move(b);
    if (split.saves == 0 && split.devastating > 0) mortal_wounds_window(state, f.batches[index].target);
}

// An attack pool (app 05.03.02): a profile and the wound rolls of its attacks.
struct WoundPool {
    AttackProfile profile;
    WoundRolls rolls;
};

// M161 (D-167, G5): "on a Critical Wound, improve the AP of that attack": the attacks that scored a critical wound are a
// pool of their own with that AP, resolved first (own decision, as the [PRECISION] pool); the others (24.23's automatic
// wounds too) keep the profile's AP.
void add_ap_pools(std::vector<WoundPool>& out, AttackProfile profile, const WoundRolls& wounds) {
    if (!profile.critical_wound_ap || wounds.critical_wounds() == 0) {
        out.push_back(WoundPool{std::move(profile), wounds});
        return;
    }
    AttackProfile sharp = profile;
    sharp.armour_penetration = *sharp.critical_wound_ap;
    sharp.critical_wound_ap.reset();
    WoundPool critical{std::move(sharp), WoundRolls{wounds.required, {}, 0}};
    WoundPool rest{std::move(profile), WoundRolls{wounds.required, {}, wounds.automatic}};
    for (const WoundRoll& r : wounds.rolls) {
        (r.outcome == WoundOutcome::CriticalWound ? critical : rest).rolls.rolls.push_back(r);
    }
    out.push_back(std::move(critical));
    out.push_back(std::move(rest));
}

// The batch's pools, in order, the first started now and the others queued in AttackFlow::pools: the last is batch
// `index` (its profile replaced), each other a batch of its own (as M151's two pools were). A pool no attack of which
// wounded is dropped. Returns false when the batch stays as it is.
bool start_pools(GameState& state, std::size_t index, const std::vector<WoundPool>& pools) {
    AttackFlow& f = flow_of(state);
    std::vector<std::pair<const WoundPool*, WoundSplit>> live;
    for (const WoundPool& p : pools) {
        const WoundSplit split = split_wounds(p.profile, p.rolls);
        if (split.saves + split.devastating > 0) live.emplace_back(&p, split);
    }
    if (live.empty() || (live.size() == 1 && live.front().first->profile == f.batches[index].profile)) return false;
    const AttackBatch base = f.batches[index];
    std::vector<std::size_t> batch_of(live.size(), index);
    for (std::size_t i = 0; i + 1 < live.size(); ++i) {
        AttackBatch pool = base;
        pool.profile = live[i].first->profile;
        f.batches.push_back(std::move(pool));
        f.batch_done.push_back(false);
        batch_of[i] = f.batches.size() - 1;
    }
    f.batches[index].profile = live.back().first->profile;
    for (std::size_t i = 1; i < live.size(); ++i) {
        f.pools.push_back(AttackPool{batch_of[i], live[i].second.saves, live[i].second.devastating});
    }
    start_pool(state, batch_of[0], live.front().second);
    return true;
}

// M151 (D-153): Hive Predators: the batch's wound rolls split into app 05.03.02's attack pools: the attacks that scored
// a critical hit, with [PRECISION] (24.28), and the others. Own decisions: the automatic wounds (24.23) and the first
// wound rolls (in roll order) are those attacks' (the dice are rolled together, D-006); the [PRECISION] pool is
// resolved first. M161 (D-167, G5): each split again by its critical wounds' AP. Returns whether the batch was split
// (or given [PRECISION] or the AP whole).
bool split_pools(GameState& state, std::size_t index, const WoundRolls& wounds) {
    AttackFlow& f = flow_of(state);
    const int hits = std::exchange(f.precision_hits, 0);
    const AttackProfile& profile = f.batches[index].profile;
    std::vector<WoundPool> pools;
    if (!profile.precision_on_critical_hit || hits <= 0) {
        if (!profile.critical_wound_ap) return false;
        add_ap_pools(pools, profile, wounds);
        return start_pools(state, index, pools);
    }
    AttackProfile precise = profile;
    precise.precision_on_critical_hit = false;
    // In the profile's canonical order (by kind, attacks.cpp), as attack_values places an Epic Challenge's.
    const WeaponAbility precision_ability = ability::Precision{};
    auto& abilities = precise.attack_time_abilities;
    abilities.insert(std::find_if(abilities.begin(), abilities.end(),
                                  [&](const WeaponAbility& x) { return x.index() > precision_ability.index(); }),
                     precision_ability);
    const auto rolled = static_cast<std::size_t>(std::max(0, std::min(hits - wounds.automatic, static_cast<int>(wounds.rolls.size()))));
    WoundRolls first{wounds.required, {wounds.rolls.begin(), wounds.rolls.begin() + static_cast<std::ptrdiff_t>(rolled)},
                     wounds.automatic};
    WoundRolls rest{wounds.required, {wounds.rolls.begin() + static_cast<std::ptrdiff_t>(rolled), wounds.rolls.end()}, 0};
    const WoundSplit a = split_wounds(precise, first);
    if (a.saves + a.devastating == 0) {  // no attack of the pool wounded: the batch as it is (but for the AP)
        if (!profile.critical_wound_ap) return false;
        add_ap_pools(pools, profile, wounds);
        return start_pools(state, index, pools);
    }
    add_ap_pools(pools, std::move(precise), first);
    add_ap_pools(pools, profile, rest);
    return start_pools(state, index, pools);
}

void after_wound_rolls(GameState& state, std::size_t index, const WoundRolls& wounds) {
    AttackFlow& f = flow_of(state);
    if (split_pools(state, index, wounds)) return;  // M151 (D-153), M161 (D-167)
    // 24.10 (D-101): the critical wounds of a [DEVASTATING WOUNDS] batch end their attack sequence: no save roll.
    const WoundSplit split = split_wounds(f.batches[index].profile, wounds);
    if (split.saves == 0 && split.devastating == 0) {
        f.batch_done[index] = true;  // every attack failed: nothing to save
        return;
    }
    start_pool(state, index, split);  // 05.03 Create Groups now
}

// The batch whose dice are being rolled (D-095).
BatchRolls& rolling_of(AttackFlow& f) {
    if (!f.rolling) throw std::logic_error("attack flow: no batch is being rolled");
    return *f.rolling;
}

// 04.03: the batch's attack dice are gathered: it is announced, with its dice.
void batch_gathered(AttackFlow& f, Events& events) {
    const std::size_t index = rolling_of(f).batch;
    events.push_back(event::AttackBatchSelected{f.attacker, index, f.batches[index].target, f.batches[index].attack_dice});
}

// 04.03 Select Enemy Unit: batch `index` is the next to resolve. D-095 (M94): its dice are rolled as the attacking
// unit's player answers each RollDice (make_attack_roll): its random A (D-069) first, which gathers it, then its hit
// rolls (05.01) and its wound rolls (05.02). A batch with no random A is gathered at once.
void select_batch(GameState& state, std::size_t index, Events& events) {
    AttackFlow& f = flow_of(state);
    f.current_target = f.batches[index].target;
    f.rolling = BatchRolls{index, std::nullopt};
    if (f.batches[index].random_attacks.empty()) batch_gathered(f, events);
}

// D-069 (04.03 Gather Attack Dice): each random A of the batch for its model and weapon, with its bonus dice added
// after; then the batch is fully gathered.
void roll_batch_attacks(GameState& state, DiceSource& dice, Events& events) {
    AttackFlow& f = flow_of(state);
    const std::size_t index = rolling_of(f).batch;
    const AttackBatch& gathering = f.batches[index];
    const std::vector<int> faces = roll_d6s(dice, random_attack_dice_count(gathering.random_attacks));
    std::vector<AttackDiceRoll> rolls = random_attacks_from_faces(gathering.random_attacks, faces);
    int attack_dice = gathering.attack_dice;
    for (const AttackDiceRoll& r : rolls) attack_dice += r.total();
    events.push_back(event::AttackDiceRolled{index, std::move(rolls), attack_dice});
    after_roll(state, RollKind::RandomAttacks, f.attacker, index, faces, {}, events);  // D-096: 15.02's window
}

// 05.01 for the batch being rolled: needs no dice for [TORRENT]'s automatic hits (24.37) or with no attack dice.
bool hit_rolls_need_dice(const AttackBatch& batch) { return !batch.profile.torrent && batch.attack_dice > 0; }

void make_batch_hit_rolls(GameState& state, DiceSource& dice, Events& events) {
    AttackFlow& f = flow_of(state);
    const BatchRolls& r = rolling_of(f);
    const AttackBatch& batch = f.batches[r.batch];
    const std::vector<int> faces = roll_hit_faces(dice, batch.profile, batch.attack_dice);
    events.push_back(event::HitRollsMade{r.batch, judge_hit_rolls(batch.profile, batch.attack_dice, faces)});
    after_roll(state, RollKind::Hit, f.attacker, r.batch, faces, {}, events);  // D-096: 15.02's window
}

// M168b (D-175): Mortal Thralls: a mortal_thralls entry for the batch's target (its record, and the DAMNED unit it
// selected), when that unit is on the battlefield and, for every model of the batch, visible to it and an eligible target
// of its attack (own decision, every model, so a mixed batch is not split). Ranged attacks only.
std::optional<std::pair<std::uint32_t, UnitId>> mortal_thralls_for(const GameState& state, const AttackFlow& f,
                                                                  const AttackBatch& batch) {
    if (!records_in_play(state) || f.context.type != AttackType::Shooting) return std::nullopt;
    const ArmyRulesState& ar = *state.army_rules;
    const Unit* attacker = state.find_unit(f.attacker);
    if (attacker == nullptr) return std::nullopt;
    for (const ActiveRuleEffect& x : state.rule_effects) {
        if (x.unit != std::optional<UnitId>(batch.target) || x.selected.empty() || x.record >= ar.records.size() ||
            x.effect >= ar.records[x.record].effects.size()) {
            continue;
        }
        const auto& blocks = ar.records[x.record].effects[x.effect].blocks;
        const bool thralls = std::any_of(blocks.begin(), blocks.end(), [](const RecordBlock& b) {
            const auto* h = std::get_if<RecordHandWritten>(&b);
            return h != nullptr && h->name == kMortalThralls;
        });
        if (!thralls) continue;
        const Unit* damned = state.find_unit(x.selected.front());
        if (damned == nullptr || is_destroyed(*damned)) continue;
        // The attack's own shooting type (10.04-10.07, 15.09), as 04.03.03's new targets read it; its [ONE SHOT]
        // weapons were spent as the attacks began (24.26), so they are read as not yet spent.
        Unit probe = *attacker;
        for (Model& m : probe.models) {
            for (Weapon& w : m.weapons) w.one_shot_spent = false;
        }
        const bool eligible = std::all_of(batch.selections.begin(), batch.selections.end(), [&](std::size_t si) {
            const WeaponSelection& sel = f.selections[si];
            const ShotDeclaration d{sel.attacker, sel.weapon_index, sel.profile_index, damned->id};
            const Model* m = find_model(probe, sel.attacker);
            // Visible to the attacking model, checked on its own (Codex review): 10.07's Indirect Shooting waives it for
            // eligibility, the stratagem doesn't.
            return m != nullptr && unit_visible_to_model(state, *m, *damned) &&
                   shot_problems(state, probe, f.shooting_type, std::span<const ShotDeclaration>(&d, 1)).empty();
        });
        if (eligible) return std::pair{x.record, damned->id};
    }
    return std::nullopt;
}

// M203 (D-233, AT3): the selected profile's own abilities, read as its name is (none for a model no longer in its unit:
// require_model would throw once the attacking model is destroyed, by its own rule or a hazard roll).
static std::vector<WeaponAbility> selected_profile_abilities(const GameState& state, UnitId attacker,
                                                             const WeaponSelection& sel) {
    const Unit* u = find_unit_anywhere(state, attacker);
    if (u == nullptr) return {};
    for (const Model& m : u->models) {
        if (m.id != sel.attacker || sel.weapon_index >= m.weapons.size()) continue;
        const Weapon& w = m.weapons[sel.weapon_index];
        if (sel.profile_index < w.profiles.size()) return w.profiles[sel.profile_index].abilities;
    }
    return {};
}

// 05.02 for the batch being rolled, one per hit (none with no hits); then the batch is no longer being rolled. A
// [TWIN-LINKED] batch with a failed wound roll waits for its attacker's re-roll choice (24.38, D-072); every other
// batch goes straight on to 05.03.
void make_batch_wound_rolls(GameState& state, DiceSource& dice, Events& events) {
    AttackFlow& f = flow_of(state);
    const BatchRolls r = rolling_of(f);
    const AttackBatch batch = f.batches[r.batch];
    const Unit& target = unit_ref(state, batch.target);
    const int toughness = target_toughness(state, target);
    // M168b (D-175): Mortal Thralls: "no roll is made; instead, your DAMNED unit suffers a number of mortal wounds equal
    // to the Damage characteristic of that attack" (each rolled hit's D, a random one rolled now by the attacker's
    // dice: own decision), counted for its retaliation once the attacking unit's attacks are resolved.
    int rolled = r.hits->hits() - f.automatic_wounds;
    if (rolled > 0) {
        if (const auto thralls = mortal_thralls_for(state, f, batch)) {
            int damage = 0;
            for (int k = 0; k < rolled; ++k) damage += std::max(0, roll_characteristic(dice, batch.profile.damage).value);
            const Side defender = target.side;
            // The count's unit is the DAMNED unit: its retaliation's subject, which suffers the mortal wounds.
            state.flow.retaliations.push_back(
                RetaliationCount{thralls->first, defender, thralls->second, f.attacker, damage, std::string(kMortalThralls)});
            events.push_back(event::RuleUsed{record_name(state, thralls->first), defender, thralls->second});
            rolled = 0;
        }
    }
    // 24.23 (M100, D-102): no wound roll for the hits that wound automatically.
    const std::vector<int> faces = roll_d6s(dice, rolled);
    if (r.hits->hits() > 0) mark_surge_hit(f, batch.target);  // M113 (D-115): 21.01 "this unit was hit" (the hits stand)
    // M166 (D-172): [HARPOONED]: "was hit by an attack made by this weapon this turn" (an enemy MONSTER or VEHICLE unit).
    if (r.hits->hits() > 0 &&
        std::any_of(batch.profile.attack_time_abilities.begin(), batch.profile.attack_time_abilities.end(),
                    [](const WeaponAbility& a) { return std::holds_alternative<ability::Harpooned>(a); }) &&
        (has_keyword(target, "MONSTER") || has_keyword(target, "VEHICLE"))) {
        if (Unit* attacker = state.find_unit(f.attacker); attacker != nullptr && attacker->side != target.side) {
            std::vector<UnitId>& hit = attacker->turn_flags.harpooned;
            if (std::find(hit.begin(), hit.end(), batch.target) == hit.end()) hit.push_back(batch.target);
        }
    }
    // M148 (D-150): a has_shot trigger's units hit (own decision: a batch's hits are each of its models', its dice
    // being rolled together, 05.01). Kept only with the records in play.
    if (r.hits->hits() > 0 && records_in_play(state) &&
        std::find(f.hit_batches.begin(), f.hit_batches.end(), r.batch) == f.hit_batches.end()) {
        f.hit_batches.push_back(r.batch);
        // M203 (D-233, AT3; Codex on PR 204): the hitting profiles' abilities as they hit, for a selection of the units
        // hit by weapons of some abilities once the unit has shot (its model can be gone by then).
        if (any_record(state, &RuleRecord::reads_hit_abilities)) {
            if (f.hit_abilities.size() < f.selections.size()) f.hit_abilities.resize(f.selections.size());
            for (const std::size_t si : batch.selections) {
                f.hit_abilities[si] = selected_profile_abilities(state, f.attacker, f.selections[si]);
            }
        }
    }
    const WoundRolls wounds = judge_wound_rolls(batch.profile, toughness, faces, f.automatic_wounds);
    // M151 (D-153): Hive Predators: the hits the attacks that scored a critical hit scored (with their sustained hits).
    if (batch.profile.precision_on_critical_hit) f.precision_hits = r.hits->critical_hits() + r.hits->sustained_hits;
    events.push_back(event::WoundRollsMade{r.batch, wounds});
    // D-096: 15.02's window; M147 (D-149): after the records' mandatory re-rolls and [TWIN-LINKED]'s choice
    // (park_twin_linked_rerolls).
    after_roll(state, RollKind::Wound, f.attacker, r.batch, faces, {}, events);
}

void declare_order(GameState& state, std::vector<std::size_t> order, Events& events) {
    AttackFlow& f = flow_of(state);
    BatchInProgress& b = *f.current;
    b.order = std::move(order);
    events.push_back(event::AllocationOrderDeclared{f.batches[b.batch].target, order_groups(b.groups, *b.order)});
}

// 05.04 Select Model by the casualty priority (D-013): the first legal model in it.
ModelChooser priority_chooser(const std::vector<ModelId>& priority) {
    return [&priority](const Unit&, std::span<const ModelId> options) {
        for (const ModelId id : priority) {
            if (std::find(options.begin(), options.end(), id) != options.end()) {
                return id;
            }
        }
        throw std::logic_error("05.04: the casualty order has no legal model");
    };
}

// 05.04 with the casualty priority (D-013), then the batch is done. D-069: a random D is rolled by `roll` for each
// attack that inflicts damage, after the priority has selected its model (the order still answers every step).
// M104 (D-106): 24.12's rolls come from `fnp` (the stored rolls), for each attack once its damage is known.
namespace {
// M168 (D-174): `target` lost one or more wounds to these attacks (its wounds remaining, or its models, fewer than
// `before`'s), kept only for a stratagem that reads it.
// The kind of the attacks (melee in the Fight phase's attacks, ranged otherwise), as the batch's 05.03 reads it.
WeaponKind attack_kind(const AttackFlow& f) {
    return f.context.type == AttackType::Fighting ? WeaponKind::Melee : WeaponKind::Ranged;
}

// M168 (D-174, Codex on PR 125): Feel No Pain for the save step `step` names (set by the batch's AllocationGate just
// before each damaging step's damage): an allocation-time grant made in this batch (Null Nodules) holds from its own
// save step on, never for the attacks allocated before it, as the batch's damage is replayed from its start.
FeelNoPainOf batch_feel_no_pain(const GameState& state, const BatchInProgress& b, const std::size_t& step) {
    FeelNoPainOf all = feel_no_pain_of(state);
    if (!all || b.allocated_grants.empty()) return all;
    return [&state, &b, &step](const Unit& unit, const Model& model, WoundOrigin origin) {
        const auto later = [&b, &step](const GrantedRule& g) {
            return std::any_of(b.allocated_grants.begin(), b.allocated_grants.end(),
                               [&](const AllocatedGrant& a) { return a.record == g.record && step < a.step; });
        };
        if (std::none_of(model.granted.begin(), model.granted.end(), later)) {
            return model_feel_no_pain(state, unit, model, origin);
        }
        Model before = model;
        std::erase_if(before.granted, later);
        return model_feel_no_pain(state, unit, before, origin);
    };
}

void note_wounded(const GameState& state, AttackFlow& f, const Unit& before, const Unit& target) {
    if (std::find(f.wounded.begin(), f.wounded.end(), target.id) != f.wounded.end()) return;
    if (remaining_wounds(target) >= remaining_wounds(before) || !stratagem_reads_wounded(state)) return;
    f.wounded.push_back(target.id);
}
}  // namespace

void resolve_casualties(GameState& state, const std::vector<ModelId>& priority, const DamageRoller& roll,
                        const FeelNoPainRoller& fnp, Events& events) {
    AttackFlow& f = flow_of(state);
    const BatchInProgress b = current_batch(f);
    const AttackBatch& batch = f.batches[b.batch];
    Unit& target = unit_ref(state, batch.target);
    const Unit before = target;
    // M148 (D-150): the attack a rule set to D 0 (Resilient Organism). M168 (D-174, Codex on PR 125): and the save
    // step each damaging attack is, for an allocation-time grant's Feel No Pain.
    std::size_t damaging_step = 0;
    AllocationGate zero;
    if (b.zero_damage || !b.allocated_grants.empty()) {
        zero = [&b, &damaging_step](std::size_t k, const Unit&, ModelId) {
            damaging_step = k;
            return b.zero_damage == k;
        };
    }
    const InflictDamageResult result = inflict_damage(target, allocation_groups(b), *b.save_rolls, batch.profile,
                                                      priority_chooser(priority), false, roll, fnp, zero,
                                                      record_damage_adjust(state),  // M164 (D-170)
                                                      batch_feel_no_pain(state, b, damaging_step));  // M168 (D-174)
    events.push_back(event::SavesResolved{target.id, result});
    note_wounded(state, f, before, target);  // M168 (D-174)
    std::vector<DamageResult> damage;  // M210 (D-240): each attack's, in order
    for (const SaveStep& step : result.steps) {
        if (step.damage) damage.push_back(*step.damage);
    }
    note_wounds_lost(state, before, damage);
    // M168 (D-174, Codex on PR 125): a retaliation's dice (Brutal Attrition) count the attacks allocated (05.03), one
    // per save roll resolved: those left once the unit was destroyed are lost (05.04), never allocated.
    note_retaliation(state, f.attacker, before, RetaliatePer::AttackAllocated, attack_kind(f),
                     static_cast<int>(result.steps.size()));
    if (std::any_of(result.steps.begin(), result.steps.end(), [](const SaveStep& s) { return s.damage.has_value(); })) {
        report_unreadable_feel_no_pain(before, events);  // D-106
    }
    for (const SaveStep& step : result.steps) {
        if (step.damage && step.damage->destroyed) {
            model_destroyed(state, before, step.damage->model, events);  // D-106: and its deadly demise (24.08)
        }
    }
    if (is_destroyed(target)) {
        // D-121: destroyed by the attacking unit. M159 (D-165): its last model, the last one destroyed.
        const Model* last = nullptr;
        for (const SaveStep& step : result.steps) {
            if (step.damage && step.damage->destroyed) last = find_model(before, step.damage->model);
        }
        unit_destroyed(state, target.id, f.attacker, true, events, last);
    }
    if (b.devastating > 0 && !is_destroyed(target)) {
        // 24.10 / 06.02 (D-101): "resolve all of the normal damage first, then resolve all of the mortal wounds": the
        // batch's critical wounds follow, with a casualty order and damage rolls of their own.
        BatchInProgress& current = *f.current;
        current.mortal = true;
        current.priority.reset();
        current.damage_rolls.clear();
        current.feel_no_pain.clear();  // D-106
        mortal_wounds_window(state, target.id);
        return;
    }
    if (b.devastating > 0) {
        // The normal damage destroyed the unit: the critical wounds' mortal wounds are lost.
        events.push_back(event::DevastatingWoundsInflicted{f.attacker, target.id, DevastatingWoundsResult{{}, 0, b.devastating}});
    }
    f.batch_done[b.batch] = true;
    f.current.reset();
}

// 24.10 with 06.02 (D-101): the batch's critical wounds inflict their mortal wounds, each on one model, selected by the
// casualty priority (D-013); then the batch is done. A random D is rolled by `roll` for each, once its model is selected.
void resolve_devastating(GameState& state, const std::vector<ModelId>& priority, const DamageRoller& roll,
                         const FeelNoPainRoller& fnp, Events& events) {
    AttackFlow& f = flow_of(state);
    const BatchInProgress b = current_batch(f);
    const AttackBatch& batch = f.batches[b.batch];
    Unit& target = unit_ref(state, batch.target);
    const Unit before = target;
    // App 24.28.01 (D-103): first to the CHARACTER group selected for the [PRECISION] attack.
    const DevastatingWoundsResult result = inflict_devastating_wounds(
        target, b.devastating, batch.profile.damage, priority_chooser(priority), false, roll, b.precision, fnp,
        attack_wound_origin(batch.profile, true).psychic_attack, feel_no_pain_of(state));  // D-144 follow-up; M168
    events.push_back(event::DevastatingWoundsInflicted{f.attacker, target.id, result});
    note_wounded(state, f, before, target);  // M168 (D-174)
    std::vector<DamageResult> damage;  // M210 (D-240): each critical wound's, in order
    for (const DevastatingStep& step : result.steps) damage.push_back(step.damage);
    note_wounds_lost(state, before, damage);
    // M168 (D-174, Codex on PR 125): and each critical wound whose mortal wounds reach a model (none once lost).
    note_retaliation(state, f.attacker, before, RetaliatePer::AttackAllocated, attack_kind(f),
                     static_cast<int>(result.steps.size()));
    if (const std::optional<RuleBlockRef>& ref = batch.profile.devastating_count) {
        // M151 (D-153): Black Crusade: the wounds its unit has inflicted using that ability this turn (the mortal
        // wounds of each critical wound that reached a model).
        for (ActiveRuleEffect& x : state.rule_effects) {
            if (x.record != ref->record || x.effect != ref->effect || x.unit != std::optional<UnitId>(f.attacker)) continue;
            for (const DevastatingStep& step : result.steps) x.wounds += step.damage.damage;
        }
    }
    if (!result.steps.empty()) report_unreadable_feel_no_pain(before, events);  // D-106
    for (const DevastatingStep& step : result.steps) {
        if (step.damage.destroyed) model_destroyed(state, before, step.damage.model, events);  // D-106 (24.08)
    }
    if (is_destroyed(target)) {
        const Model* last = nullptr;  // M159 (D-165)
        for (const DevastatingStep& step : result.steps) {
            if (step.damage.destroyed) last = find_model(before, step.damage.model);
        }
        unit_destroyed(state, target.id, f.attacker, true, events, last);  // D-121
    }
    f.batch_done[b.batch] = true;
    f.current.reset();
}

// A random D rolled from the engine's dice (D-069), as the attack resolves.
DamageRoller dice_roller(DiceSource& dice) {
    return [&dice](const DiceExpr& d) { return roll_characteristic(dice, d); };
}

// D-096 (M95): a random D is rolled per attack that inflicts damage, each its own Damage roll. Replays 05.04 on a copy
// of the target with the rolls made so far (BatchInProgress::damage_rolls): either every damaging attack has its roll
// (complete), or `model` is the one the next attack's damage goes to (05.04 Select Model, by the casualty priority).
// M104 (D-106): and 24.12's Feel No Pain roll per damaging attack (BatchInProgress::feel_no_pain), after its damage
// roll: `roll` says which is next, `wounds` the D6s a Feel No Pain roll makes.
struct DamagePlan {
    bool complete = false;
    ModelId model;
    RollKind roll = RollKind::Damage;
    int wounds = 0;
    // M148 (D-150): the save step whose attack is allocated to `model` waits for its player's AttackAllocated window
    // first (Resilient Organism), before its damage roll.
    std::optional<std::size_t> allocation{};
};

// The stored Feel No Pain rolls handed back in order, `wounds` D6s at a time.
FeelNoPainRoller stored_feel_no_pain(const std::vector<int>& dice, std::size_t& next) {
    return [&dice, &next](const Unit&, ModelId, int wounds) {
        const auto w = static_cast<std::size_t>(wounds);
        if (next + w > dice.size()) throw std::logic_error("D-106: a Feel No Pain roll is missing");
        std::vector<int> out(dice.begin() + static_cast<std::ptrdiff_t>(next),
                             dice.begin() + static_cast<std::ptrdiff_t>(next + w));
        next += w;
        return out;
    };
}

DamagePlan plan_damage(const GameState& state, const AttackFlow& f) {
    const BatchInProgress& b = current_batch(f);
    const AttackBatch& batch = f.batches[b.batch];
    const std::vector<ModelId>& priority = b.priority.value();
    const ModelChooser by_priority = priority_chooser(priority);
    std::optional<ModelId> chosen;
    const ModelChooser recording = [&](const Unit& u, std::span<const ModelId> options) {
        chosen = by_priority(u, options);
        return *chosen;
    };
    std::size_t next = 0;
    std::optional<DamagePlan> needed;
    const DamageRoller roll = [&](const DiceExpr& d) {
        if (next < b.damage_rolls.size()) return b.damage_rolls[next++];
        if (!needed) needed = DamagePlan{false, chosen.value(), RollKind::Damage, 0};  // the first without a roll yet
        return damage_stand_in(d);  // the rest of the replay is not used
    };
    std::size_t fnp_next = 0;
    const FeelNoPainRoller fnp = [&](const Unit& u, ModelId m, int wounds) {
        if (fnp_next + static_cast<std::size_t>(wounds) <= b.feel_no_pain.size()) {
            return stored_feel_no_pain(b.feel_no_pain, fnp_next)(u, m, wounds);
        }
        if (fnp_next != b.feel_no_pain.size()) throw std::logic_error("D-106: Feel No Pain rolls out of step");
        if (!needed) needed = DamagePlan{false, m, RollKind::FeelNoPain, wounds};  // D-106: 24.12 next
        return feel_no_pain_stand_in(u, m, wounds);
    };
    // M148 (D-150): an attack allocated to a model whose rule can set its D to 0 waits for that rule's window (each save
    // step once: allocations_answered); the step it was used for has D 0.
    std::optional<DamagePlan> alloc;
    AllocationGate gate;
    std::size_t damaging_step = 0;  // M168 (D-174, Codex on PR 125): the damaging attack's save step
    if (records_in_play(state)) {
        gate = [&](std::size_t k, const Unit& t, ModelId m) {
            damaging_step = k;
            if (b.zero_damage == k) return true;
            if (!needed && !alloc && k >= b.allocations_answered && allocation_rule(state, t, m)) {
                alloc = DamagePlan{false, m, RollKind::Damage, 0, k};
            }
            return false;
        };
    }
    Unit copy = unit_ref(state, batch.target);
    // ask_when_forced: the chooser hears every damaging step, so `chosen` is that step's model (D-051's preview does
    // the same).
    if (b.mortal) {
        // D-101: 24.10's mortal wounds, one damage roll per critical wound that reaches a model.
        (void)inflict_devastating_wounds(copy, b.devastating, batch.profile.damage, recording, true, roll, b.precision,
                                         fnp, attack_wound_origin(batch.profile, true).psychic_attack,
                                         feel_no_pain_of(state));  // M168 (D-174)
    } else {
        (void)inflict_damage(copy, allocation_groups(b), *b.save_rolls, batch.profile, recording, true, roll, fnp, gate,
                             record_damage_adjust(state), batch_feel_no_pain(state, b, damaging_step));  // M164, M168
    }
    if (alloc) return *alloc;
    if (needed) return *needed;
    return DamagePlan{true, ModelId{}};
}

// The pending damage-step roll's RollDice: a Damage roll is the attacking unit's player's (D-069), a Feel No Pain roll
// the target's controlling player's (24.12).
PendingDecision damage_step_roll(const GameState& state, const AttackFlow& f, const DamagePlan& plan) {
    if (plan.roll == RollKind::FeelNoPain) {
        const Unit& target = unit_ref(state, f.batches[current_batch(f).batch].target);
        return PendingDecision{target.side, decision::RollDice{RollKind::FeelNoPain, target.id}};
    }
    return PendingDecision{unit_ref(state, f.attacker).side, decision::RollDice{RollKind::Damage, f.attacker}};
}

// M159 (D-165): 22.03: a batch of a weapon with [PSYCHIC] (kept among its attack-time abilities).
static bool psychic_profile(const AttackProfile& profile) {
    return std::any_of(profile.attack_time_abilities.begin(), profile.attack_time_abilities.end(),
                       [](const WeaponAbility& a) { return std::holds_alternative<ability::Psychic>(a); });
}


void finish_attacks(GameState& state, Events& events) {
    // M113 (D-115): 21.01 "when an enemy unit has shot": the surge moves those attacks triggered (none without surge
    // rules), offered once the attacks' own rules (emergency disembarks, deadly demises) are resolved.
    if (!state.flow.attack->surge_watch.empty()) queue_surges(state, *state.flow.attack, events);
    // M148 (D-150): "after this unit (model) has shot": its ranged attacks are resolved.
    std::optional<Trigger> shot;
    // M159 (D-165, T1): "after this unit has fought": its melee attacks are resolved (12.05, before it consolidates).
    const bool fought = records_in_play(state) && state.flow.attack->context.type == AttackType::Fighting &&
                        trigger_in_play(state, RecordTrigger::HasFought);
    if (records_in_play(state) && (state.flow.attack->context.type == AttackType::Shooting || fought)) {
        const AttackFlow& f = *state.flow.attack;
        Trigger t;
        t.kind = fought ? RecordTrigger::HasFought : RecordTrigger::HasShot;
        t.unit = f.attacker;
        t.destroyed = f.destroyed;  // M159 (D-165): "if those attacks destroyed ..."
        t.wounded = f.wounded;      // M168 (D-174): the units that lost wounds to them
        for (const std::size_t b : f.hit_batches) {  // M159 (D-165, C9): the units hit by [PSYCHIC] attacks
            if (!psychic_profile(f.batches[b].profile)) continue;
            for (const std::size_t si : f.batches[b].selections) {
                t.psychic_hits.emplace_back(f.selections[si].attacker, f.batches[b].target);
            }
        }
        for (const WeaponSelection& sel : f.selections) {
            if (std::find(t.shooters.begin(), t.shooters.end(), sel.attacker) == t.shooters.end()) {
                t.shooters.push_back(sel.attacker);
            }
            if (!sel.no_target && std::find(t.targets.begin(), t.targets.end(), sel.target) == t.targets.end()) {
                t.targets.push_back(sel.target);  // M168b (D-175)
            }
        }
        note_aimed(state, f.attacker, f.selections, t);
        // M209 (D-239): and each weapon's first target where it selected a new one (04.03.03): it was selected for that
        // weapon too, so a rule about a named weapon's targets rolls near both (Concussive Wave). The done batch keeps it.
        std::vector<WeaponSelection> replaced;
        for (const AttackBatch& b : f.batches) {
            for (const std::size_t si : b.selections) {
                if (f.selections[si].target == b.target) continue;
                replaced.push_back(f.selections[si]);
                replaced.back().target = b.target;
            }
        }
        note_aimed(state, f.attacker, replaced, t);
        t.targeted = f.targeted;  // M168b (D-175): as they were when targeted
        for (const std::size_t b : f.hit_batches) {
            for (const std::size_t si : f.batches[b].selections) {
                t.hits.emplace_back(f.selections[si].attacker, f.batches[b].target);
                t.hit_profiles.push_back(selected_profile_name(state, f.attacker, f.selections[si]));  // M167 (D-173)
                t.hit_abilities.push_back(si < f.hit_abilities.size() ? f.hit_abilities[si]  // D-233: as they hit
                                                                      : selected_profile_abilities(state, f.attacker,
                                                                                                   f.selections[si]));
            }
        }
        shot = std::move(t);
    }
    // M149 (D-151): "until the attacking unit has finished making its attacks" (Contemptuous Disregard).
    end_rule_effects(state, RuleLifetime::Attacks, Side::A);
    // M158 (D-164): "until this unit has shot" (Eye of Oblivion's detection range).
    if (shot && shot->kind == RecordTrigger::HasShot) end_unit_rule_effects(state, RuleLifetime::UntilHasShot, *shot->unit);
    const UnitId attacker = state.flow.attack->attacker;
    state.flow.attack.reset();
    state.flow.activation.reset();
    if (state.flow.rule_shooter && state.flow.rule_shooter->unit == attacker) state.flow.rule_shooter.reset();  // D-175
    end_firing_deck(state);  // M111 (D-113): 24.14 step 3, "until this TRANSPORT has resolved all of its attacks"
    if (shot) fire_trigger(state, *shot, events);
    queue_retaliations(state, attacker);  // M168 (D-174)
}

bool side_has_models(const GameState& state, Side side) {
    return std::any_of(state.units.begin(), state.units.end(),
                       [side](const Unit& u) { return u.side == side && !is_destroyed(u); });
}

// 24.15 [HAZARDOUS]: after the unit has resolved all of its attacks, one hazard roll (06.03) for it per
// [HAZARDOUS] weapon selected, made simultaneously. D-071: none are made if the unit is gone, or if no enemy
// model is left (D-007 ends the game once the attacks are resolved).
bool attack_hazard_rolls_owed(const GameState& state, const AttackFlow& f) {
    if (f.hazard_rolls <= 0) return false;
    const Unit& unit = unit_ref(state, f.attacker);
    // D-271: in a mission-pack game the battle goes on with no enemy model left (D-128), so the rolls are made.
    return !is_destroyed(unit) && (is_mission_pack(state) || side_has_models(state, opponent(unit.side)));
}

void make_attack_hazard_rolls(GameState& state, DiceSource& dice, Events& events) {
    AttackFlow& f = flow_of(state);
    const int count = f.hazard_rolls;
    f.hazard_rolls = 0;
    const Unit& unit = unit_ref(state, f.attacker);
    const std::vector<int> faces = roll_d6s(dice, count);
    events.push_back(event::HazardRollsMade{unit.id, judge_hazard_rolls_each(unit, faces, f.hazard_modifiers)});
    after_roll(state, RollKind::Hazard, unit.id, 0, faces, {}, events);  // D-096: 15.02's window
}

// 06.02 for the attacking unit's hazard mortal wounds, with its player's casualty priority (D-013).
void resolve_attack_mortal_wounds(GameState& state, const std::vector<ModelId>& priority, Events& events) {
    AttackFlow& f = flow_of(state);
    const int count = f.pending_mortal_wounds;
    f.pending_mortal_wounds = 0;
    inflict_mortal_wounds_by_priority(state, unit_ref(state, f.attacker), count, priority, events);
}

// 24.28 [PRECISION] (M101, D-103): the CHARACTER models of the batch's target whose allocation group the attacking
// unit's player can select: each is in the unit, is the model of a CHARACTER group, and is visible (06.01, 13.07-13.11)
// to one or more of the attacking models (those whose weapons are in the batch). Empty without the ability, or when the
// target has one allocation group (nothing to select).
std::vector<ModelId> precision_options(const GameState& state, const AttackFlow& f, const BatchInProgress& b) {
    std::vector<ModelId> out;
    const AttackBatch& batch = f.batches[b.batch];
    if (!precision(batch.profile) || b.groups.size() < 2) return out;
    const Unit& target = unit_ref(state, batch.target);
    const Unit& attacker = unit_ref(state, f.attacker);
    std::vector<const Model*> attackers;
    for (const std::size_t s : batch.selections) {
        const Model* m = find_model(attacker, f.selections[s].attacker);
        if (m != nullptr && std::find(attackers.begin(), attackers.end(), m) == attackers.end()) attackers.push_back(m);
    }
    for (const AllocationGroup& g : b.groups) {
        if (!g.character) continue;
        for (const ModelId id : g.models) {
            const Model* character = find_model(target, id);
            if (character == nullptr) continue;
            const bool seen = std::any_of(attackers.begin(), attackers.end(), [&](const Model* m) {
                return model_visible_to_model(state, *m, target, *character);
            });
            if (seen) out.push_back(id);
        }
    }
    return out;
}

std::vector<ModelId> model_ids(const Unit& unit) {
    std::vector<ModelId> out;
    for (const Model& m : unit.models) {
        out.push_back(m.id);
    }
    return out;
}

}  // namespace

// M167 (D-173): the name of the profile a selection made its attacks with (empty if its model is gone).
std::string selected_profile_name(const GameState& state, UnitId attacker, const WeaponSelection& sel) {
    const Unit* u = find_unit_anywhere(state, attacker);
    if (u == nullptr) return {};
    for (const Model& m : u->models) {
        if (m.id != sel.attacker || sel.weapon_index >= m.weapons.size()) continue;
        const Weapon& w = m.weapons[sel.weapon_index];
        if (sel.profile_index < w.profiles.size()) return w.profiles[sel.profile_index].name;
    }
    return {};
}

// M181 (D-198, F5): each attacking model's target with its weapon (Thundershock: "the target of that weapon").
void note_aimed(const GameState& state, UnitId attacker, const std::vector<WeaponSelection>& selections, Trigger& t) {
    for (const WeaponSelection& sel : selections) {
        if (sel.no_target) continue;  // M210 (D-240): a Plasma Warhead selects no target
        t.aimed.emplace_back(sel.attacker, sel.target);
        t.aimed_profiles.push_back(selected_profile_name(state, attacker, sel));
    }
}

std::optional<PendingDecision> attack_decision(const GameState& state) {
    const AttackFlow& f = flow_of(state);
    if (f.rolling) {
        // D-095 (M94): the batch's dice wait for the attacking unit's player, roll by roll; one that needs no dice is made
        // at once (attack_progress).
        const AttackBatch& batch = f.batches[f.rolling->batch];
        const Side side = unit_ref(state, f.attacker).side;
        if (!batch.random_attacks.empty()) {
            return PendingDecision{side, decision::RollDice{RollKind::RandomAttacks, f.attacker}};  // D-069
        }
        if (!f.rolling->hits) {
            if (!hit_rolls_need_dice(batch)) return std::nullopt;
            return PendingDecision{side, decision::RollDice{RollKind::Hit, f.attacker}};  // 05.01
        }
        const HitRolls& hits = *f.rolling->hits;
        // M102 (D-104): 24.36's random X, one roll per critical hit, once the hit rolls stand.
        if (random_sustained_dice(batch.profile, hits) > 0 && hits.sustained_rolls.empty()) {
            return PendingDecision{side, decision::RollDice{RollKind::SustainedHits, f.attacker}};
        }
        // M102 (D-104): 24.23 with [DEVASTATING WOUNDS]: the attacker chooses the critical hits that wound automatically.
        if (lethal_choice_needed(batch.profile, hits) && !f.rolling->lethal_chosen) {
            return PendingDecision{side, decision::ChooseAutomaticWounds{f.attacker}};
        }
        // 24.23 (D-102): with every hit an automatic wound there are no wound dice either.
        if (hits.hits() - f.automatic_wounds == 0) return std::nullopt;
        return PendingDecision{side, decision::RollDice{RollKind::Wound, f.attacker}};  // 05.02
    }
    if (f.wound_rerolls) {
        // 24.38 (D-072): the attacking unit's player (the active player, 01.03) chooses the wound rolls to re-roll.
        return PendingDecision{unit_ref(state, f.attacker).side, decision::RerollWoundRolls{f.attacker}};
    }
    if (!f.current && f.pending_mortal_wounds > 0) {
        // 06.02 Select Model for the hazard mortal wounds (24.15), answered once by the attacking unit's player
        // (D-013). Every mortal wound selects a model, so they are always asked (D-051).
        const Unit& attacker = unit_ref(state, f.attacker);
        if (!is_destroyed(attacker)) return PendingDecision{attacker.side, decision::OrderCasualties{attacker.id}};
        return std::nullopt;
    }
    if (f.current) {
        const BatchInProgress& b = *f.current;
        const AttackBatch& batch = f.batches[b.batch];
        const Unit& target = unit_ref(state, batch.target);
        if (b.mortal) {
            // 24.10 / 06.02 (D-101): the target's controlling player selects the models for the critical wounds' mortal
            // wounds (one casualty order, D-013; always asked, D-051); then a random D waits for the attacking unit's
            // player, one Damage roll per critical wound (as D-096).
            if (!b.priority) return PendingDecision{target.side, decision::OrderCasualties{batch.target}};
            const DamagePlan plan = plan_damage(state, f);
            if (plan.complete) return std::nullopt;
            return damage_step_roll(state, f, plan);  // D-096, D-106
        }
        if (!b.precision_decided && !precision_options(state, f, b).empty()) {
            // 24.28 (M101, D-103): "at the start of the Allocation Order step" the attacking unit's player can select
            // the group of a visible CHARACTER model.
            return PendingDecision{unit_ref(state, f.attacker).side,
                                   decision::SelectPrecisionGroup{f.attacker, batch.target}};
        }
        if (!b.order) {
            if (legal_allocation_order_count(target, b.groups, 2) > 1) {  // D-273: counted, not listed
                return PendingDecision{target.side, decision::DeclareAllocationOrder{batch.target}};  // 05.03
            }
            return std::nullopt;
        }
        if (!b.save_rolls) {
            // D-095 (M94): 05.03 Make Save Rolls waits for the opposing player (the target's controlling player).
            return PendingDecision{target.side, decision::RollDice{RollKind::Save, batch.target}};
        }
        if (b.priority) {
            // D-096 (M95, replaces D-095 part 3): with the casualty order given, each attack that inflicts damage with
            // a random D (D-069) waits for the attacking unit's player's Damage roll; with all of them made, the batch
            // resolves (attack_progress).
            // M104 (D-106): and each attack's Feel No Pain roll (24.12), the target's player's.
            const DamagePlan plan = plan_damage(state, f);
            if (plan.complete || plan.allocation) return std::nullopt;  // M148 (D-150): the window opens (progress)
            return damage_step_roll(state, f, plan);
        }
        if (casualty_decision_needed(state, f)) {
            return PendingDecision{target.side, decision::OrderCasualties{batch.target}};  // 05.04, D-013, D-051
        }
        return std::nullopt;
    }
    if (!f.pools.empty()) return std::nullopt;  // M151 (D-153): the next attack pool starts (progress)
    if (has_lost_batches(state, f)) {
        // 04.03.03 (D-093): the attacking unit's player can select new targets when one exists; otherwise the attacks
        // are lost (attack_progress).
        if (any_retarget_option(state, f)) {
            return PendingDecision{unit_ref(state, f.attacker).side, decision::RetargetAttacks{f.attacker}};
        }
        return std::nullopt;
    }
    const std::size_t options = batch_options(state, f).size();
    if (options > 1) {
        return PendingDecision{unit_ref(state, f.attacker).side, decision::SelectAttackBatch{f.attacker}};  // 04.03
    }
    if (options == 0 && attack_hazard_rolls_owed(state, f)) {
        // D-095 (M94): 24.15's hazard rolls (06.03) wait for the attacking unit's player.
        return PendingDecision{unit_ref(state, f.attacker).side, decision::RollDice{RollKind::Hazard, f.attacker}};
    }
    return std::nullopt;
}

void attack_progress(GameState& state, DiceSource& dice, Events& events) {
    AttackFlow& f = flow_of(state);
    if (f.rolling) {
        // D-095: a roll that needs no dice is made at once: [TORRENT]'s automatic hits, or wound rolls with no hits.
        if (!f.rolling->hits) {
            make_batch_hit_rolls(state, dice, events);
        } else {
            make_batch_wound_rolls(state, dice, events);
        }
        return;
    }
    if (f.wound_rerolls) {
        throw std::logic_error("attack flow: the wound rolls wait for the attacker's re-roll choice (24.38)");
    }
    if (f.current) {
        BatchInProgress& b = *f.current;
        const AttackBatch& batch = f.batches[b.batch];
        if (b.mortal) {
            // D-101: the casualty order is given and every damage roll the critical wounds need is made.
            const std::vector<ModelId> priority = b.priority.value();
            const std::vector<CharacteristicRoll> rolls = b.damage_rolls;
            const std::vector<int> fnp_dice = b.feel_no_pain;
            std::size_t next = 0;
            std::size_t fnp_next = 0;
            const DamageRoller stored = [&rolls, &next](const DiceExpr&) {
                if (next >= rolls.size()) throw std::logic_error("D-101: a damage roll is missing");
                return rolls[next++];
            };
            resolve_devastating(state, priority, stored, stored_feel_no_pain(fnp_dice, fnp_next), events);
            return;
        }
        if (!b.order) {
            // Only one legal allocation order: declared without asking.
            declare_order(state, first_legal_allocation_order(unit_ref(state, batch.target), b.groups), events);  // D-273
            return;
        }
        if (!b.save_rolls) {
            throw std::logic_error("attack flow: the batch's save rolls wait for a player (D-095)");
        }
        if (b.priority) {
            if (records_in_play(state)) {
                // M148 (D-150): an attack allocated to a model with a rule that answers it (Resilient Organism).
                if (const DamagePlan plan = plan_damage(state, f); plan.allocation) {
                    open_allocation_window(state, batch.target, plan.model, *plan.allocation);
                    return;
                }
            }
            // D-096: every damage roll the batch needs is made; 05.04 resolves with them, in the order they were made.
            const std::vector<ModelId> priority = *b.priority;
            const std::vector<CharacteristicRoll> rolls = b.damage_rolls;
            const std::vector<int> fnp_dice = b.feel_no_pain;
            std::size_t next = 0;
            std::size_t fnp_next = 0;
            const DamageRoller stored = [&rolls, &next](const DiceExpr&) {
                if (next >= rolls.size()) throw std::logic_error("D-096: a damage roll is missing");
                return rolls[next++];
            };
            resolve_casualties(state, priority, stored, stored_feel_no_pain(fnp_dice, fnp_next), events);
            return;
        }
        // No save roll inflicts damage (D-051): nothing to select, any priority gives the same result.
        resolve_casualties(state, model_ids(unit_ref(state, batch.target)), dice_roller(dice), {}, events);
        return;
    }

    if (!f.pools.empty()) {
        // M151 (D-153): app 05.03.02: the next attack pool, its groups created now; lost when the target is destroyed
        // (05.04: "any excess attacks are lost").
        const AttackPool pool = f.pools.front();
        f.pools.erase(f.pools.begin());
        const Unit* target = state.find_unit(f.batches[pool.batch].target);
        if (target == nullptr || is_destroyed(*target)) {
            f.batch_done[pool.batch] = true;
            return;
        }
        start_pool(state, pool.batch, WoundSplit{pool.saves, pool.devastating});
        return;
    }
    if (f.pending_mortal_wounds > 0) {
        // Only reached when the attacking unit is gone (attack_decision asks otherwise): nothing to inflict.
        f.pending_mortal_wounds = 0;
        return;
    }
    // 04.03.03 (D-093): batches against a target that is no longer on the battlefield, none of whose weapons has
    // another eligible target, are lost.
    bool dropped = false;
    for (std::size_t i = 0; i < f.batches.size(); ++i) {
        if (!f.batch_done[i] && target_gone(state, f.batches[i])) {
            f.batch_done[i] = true;
            // D-069: a random A not rolled yet is lost unrolled.
            events.push_back(
                event::AttacksLost{f.batches[i].target, i, f.batches[i].attack_dice, f.batches[i].random_attacks});
            dropped = true;
        }
    }
    if (dropped) {
        return;
    }

    const std::vector<std::size_t> options = batch_options(state, f);
    if (options.empty()) {
        // 04.03: all weapons have been used; the attacks have been resolved. Then 24.15's hazard rolls, which wait for
        // the attacking unit's player (attack_decision) unless none are made (D-071).
        // M151 (D-153): app 05.04.05: the unit's destroyed models that fought are removed from play now.
        if (!state.flow.fighting_dead.empty()) remove_fighting_dead(state, f.attacker, events);
        if (f.hazard_rolls > 0) {
            f.hazard_rolls = 0;
            return;
        }
        finish_attacks(state, events);
        return;
    }
    select_batch(state, options.front(), events);  // only one option (otherwise a decision)
}

// ---- D-095 (M94): the rolls an attack waits for ----

void make_attack_roll(GameState& state, RollKind roll, DiceSource& dice, Events& events) {
    AttackFlow& f = flow_of(state);
    switch (roll) {
        case RollKind::RandomAttacks:
            roll_batch_attacks(state, dice, events);  // D-069
            return;
        case RollKind::Hit:
            make_batch_hit_rolls(state, dice, events);  // 05.01
            return;
        case RollKind::Wound:
            make_batch_wound_rolls(state, dice, events);  // 05.02
            return;
        case RollKind::Save: {
            const BatchInProgress& b = *f.current;
            const UnitId target = f.batches[b.batch].target;
            const std::vector<int> faces = make_save_rolls(dice, b.wounds);  // 05.03 Make Save Rolls
            events.push_back(event::SaveRollsMade{target, faces});
            after_roll(state, RollKind::Save, target, b.batch, faces, {}, events);  // D-096: the defender's window
            return;
        }
        case RollKind::Damage: {
            // D-096: the next attack's random D (D-069), once its model is selected (05.04): then 15.02's window; the
            // batch resolves when every damaging attack has its roll.
            const DamagePlan plan = plan_damage(state, f);
            if (plan.complete || plan.roll != RollKind::Damage) {
                throw std::logic_error("D-096: no attack waits for a damage roll");
            }
            const std::size_t index = f.current->batch;
            const AttackBatch& batch = f.batches[index];
            const CharacteristicRoll damage = roll_characteristic(dice, batch.profile.damage);
            events.push_back(event::DamageRolled{f.attacker, batch.target, plan.model, batch.profile.damage, damage});
            after_roll(state, RollKind::Damage, f.attacker, index, damage.dice, {}, events);
            return;
        }
        case RollKind::Hazard:
            make_attack_hazard_rolls(state, dice, events);  // 24.15
            return;
        case RollKind::FeelNoPain: {
            // D-106: 24.12 for the next damaging attack (or critical wound), a D6 per wound its model would lose, made
            // by the target's player; 15.02 does not list it, so no window follows.
            const DamagePlan plan = plan_damage(state, f);
            if (plan.complete || plan.roll != RollKind::FeelNoPain) {
                throw std::logic_error("D-106: no attack waits for a Feel No Pain roll");
            }
            BatchInProgress& b = f.current.value();
            const Unit& target = unit_ref(state, f.batches[b.batch].target);
            const std::vector<int> faces = roll_d6s(dice, plan.wounds);
            const Model* model = find_model(target, plan.model);
            const WoundOrigin origin = attack_wound_origin(f.batches[b.batch].profile, b.mortal);  // D-144 follow-up
            events.push_back(event::FeelNoPainRolled{
                target.id, plan.model,
                (model != nullptr ? model_feel_no_pain(state, target, *model, origin)
                                  : unit_feel_no_pain(state, target, origin)).value(),
                faces});
            b.feel_no_pain.insert(b.feel_no_pain.end(), faces.begin(), faces.end());
            return;
        }
        case RollKind::SustainedHits: {
            // M102 (D-104): 24.36's random X per critical hit; 15.02 does not list it, so no window follows.
            BatchRolls& r = rolling_of(f);
            const AttackProfile& profile = f.batches[r.batch].profile;
            HitRolls& hits = r.hits.value();
            apply_random_sustained_hits(profile, hits, roll_d6s(dice, random_sustained_dice(profile, hits)));
            events.push_back(event::SustainedHitsRolled{r.batch, random_sustained_hits(profile).value(),
                                                        hits.sustained_rolls, hits.sustained_hits});
            return;
        }
        case RollKind::Advance:
        case RollKind::Charge:
        case RollKind::BattleShock:
        case RollKind::Explosives:      // D-099: a stratagem's effect, not an attack
        case RollKind::CrushingImpact:
        case RollKind::MeleeAttacks:    // D-104: before the attacks start (fight.cpp)
        case RollKind::DeadlyDemise:    // D-106: after the attacks (unit_abilities.cpp)
        case RollKind::DeadlyDemiseWounds:
        case RollKind::Surge:  // D-115: not an attack, and 15.02 doesn't list it
        case RollKind::Mobile:  // D-117: not an attack, and 15.02 doesn't list it
        case RollKind::RollOff:  // D-128: not an attack, and 15.02 doesn't list it
        case RollKind::SecondaryDraw:  // D-129: not an attack, and 15.02 doesn't list it
        case RollKind::Reroll:  // D-149: a window's re-roll (stratagems.cpp)
        case RollKind::RuleTest:  // D-150: a triggered rule's rolls (triggered_rules.cpp)
        case RollKind::RuleMortalWounds:
        case RollKind::RuleRoll:
        case RollKind::FightOnDeath:  // D-153: after the attacks (unit_abilities.cpp)
        case RollKind::SetBackUp:     // M168b (D-175): at the end of the phase (long_tail.cpp)
        case RollKind::FightMove:     // M181 (D-198): before a pile-in or consolidation move (movement.cpp)
            break;
    }
    throw std::logic_error("attack flow: an attack makes no " + std::string(roll_kind_name(roll)) + " roll");
}

// D-096 (M95): an attack roll as it stands once its window closes (or at once): M94's consequence, with the typed result
// rebuilt from the dice by the judge the roll used.
void apply_attack_roll(GameState& state, RollKind roll, std::size_t batch, const std::vector<int>& faces,
                       Events& events) {
    AttackFlow& f = flow_of(state);
    switch (roll) {
        case RollKind::RandomAttacks: {
            AttackBatch& gathering = f.batches[batch];
            for (const AttackDiceRoll& r : random_attacks_from_faces(gathering.random_attacks, faces)) {
                gathering.attack_dice += r.total();
            }
            gathering.random_attacks.clear();
            batch_gathered(f, events);  // 04.03: announced with its dice (D-069)
            return;
        }
        case RollKind::Hit: {
            const AttackBatch& b = f.batches[batch];
            rolling_of(f).hits = judge_hit_rolls(b.profile, b.attack_dice, faces);
            // 24.23 [LETHAL HITS] (M100, D-102): the hit rolls stand, so its critical hits wound automatically.
            f.automatic_wounds = automatic_wounds(b.profile, *f.rolling->hits);
            return;
        }
        case RollKind::Wound: {
            const AttackBatch b = f.batches[batch];
            const WoundRolls wounds = judge_wound_rolls(b.profile, target_toughness(state, unit_ref(state, b.target)), faces,
                                                        f.automatic_wounds);
            f.rolling.reset();  // the batch is no longer being rolled (already so after a Twin-linked re-roll)
            f.automatic_wounds = 0;
            after_wound_rolls(state, batch, wounds);
            return;
        }
        case RollKind::Save:
            f.current.value().save_rolls = faces;  // 05.03 (unmodified, roll order)
            return;
        case RollKind::Hazard:
            // 06.03: 1 mortal wound per failure, or 3 for MONSTER/VEHICLE units (24.15).
            f.pending_mortal_wounds =
                judge_hazard_rolls_each(unit_ref(state, f.attacker), faces, f.hazard_modifiers).mortal_wounds;
            return;
        case RollKind::Damage: {
            BatchInProgress& b = f.current.value();
            b.damage_rolls.push_back(characteristic_from_faces(f.batches[b.batch].profile.damage, faces));
            return;
        }
        case RollKind::Advance:
        case RollKind::Charge:
        case RollKind::BattleShock:
        case RollKind::Explosives:      // D-099: a stratagem's effect, not an attack
        case RollKind::CrushingImpact:
        case RollKind::SustainedHits:   // D-104: no window follows it
        case RollKind::MeleeAttacks:    // D-104: fight.cpp
        case RollKind::FeelNoPain:      // D-106: no window follows it
        case RollKind::DeadlyDemise:
        case RollKind::DeadlyDemiseWounds:
        case RollKind::Surge:  // D-115: not an attack, and 15.02 doesn't list it
        case RollKind::Mobile:  // D-117: not an attack, and 15.02 doesn't list it
        case RollKind::RollOff:  // D-128: not an attack, and 15.02 doesn't list it
        case RollKind::SecondaryDraw:  // D-129: not an attack, and 15.02 doesn't list it
        case RollKind::Reroll:  // D-149: a window's re-roll (stratagems.cpp)
        case RollKind::RuleTest:  // D-150: a triggered rule's rolls (triggered_rules.cpp)
        case RollKind::RuleMortalWounds:
        case RollKind::RuleRoll:
        case RollKind::FightOnDeath:  // D-153: after the attacks (unit_abilities.cpp)
        case RollKind::SetBackUp:     // M168b (D-175): at the end of the phase (long_tail.cpp)
        case RollKind::FightMove:     // M181 (D-198): before a pile-in or consolidation move (movement.cpp)
            break;
    }
    throw std::logic_error("attack flow: no " + std::string(roll_kind_name(roll)) + " roll waits in a window");
}

event::RerolledRoll attack_roll_result(const GameState& state, RollKind roll, std::size_t batch,
                                       const std::vector<int>& faces) {
    const AttackFlow& f = flow_of(state);
    switch (roll) {
        case RollKind::RandomAttacks: {
            const AttackBatch& b = f.batches[batch];
            std::vector<AttackDiceRoll> rolls = random_attacks_from_faces(b.random_attacks, faces);
            int attack_dice = b.attack_dice;
            for (const AttackDiceRoll& r : rolls) attack_dice += r.total();
            return event::AttackDiceRolled{batch, std::move(rolls), attack_dice};
        }
        case RollKind::Hit: {
            const AttackBatch& b = f.batches[batch];
            return event::HitRollsMade{batch, judge_hit_rolls(b.profile, b.attack_dice, faces)};
        }
        case RollKind::Wound: {
            const AttackBatch& b = f.batches[batch];
            return event::WoundRollsMade{
                batch, judge_wound_rolls(b.profile, target_toughness(state, unit_ref(state, b.target)), faces,
                                         f.automatic_wounds)};
        }
        case RollKind::Save:
            return event::SaveRollsMade{f.batches[batch].target, faces};
        case RollKind::Hazard:
            return event::HazardRollsMade{f.attacker,
                                          judge_hazard_rolls_each(unit_ref(state, f.attacker), faces, f.hazard_modifiers)};
        case RollKind::Damage: {
            const AttackBatch& b = f.batches[batch];
            return event::DamageRolled{f.attacker, b.target, plan_damage(state, f).model, b.profile.damage,
                                       characteristic_from_faces(b.profile.damage, faces)};
        }
        case RollKind::Advance:
        case RollKind::Charge:
        case RollKind::BattleShock:
        case RollKind::Explosives:      // D-099: a stratagem's effect, not an attack
        case RollKind::CrushingImpact:
        case RollKind::SustainedHits:   // D-104: no window follows it
        case RollKind::MeleeAttacks:    // D-104: fight.cpp
        case RollKind::FeelNoPain:      // D-106: no window follows it
        case RollKind::DeadlyDemise:
        case RollKind::DeadlyDemiseWounds:
        case RollKind::Surge:  // D-115: not an attack, and 15.02 doesn't list it
        case RollKind::Mobile:  // D-117: not an attack, and 15.02 doesn't list it
        case RollKind::RollOff:  // D-128: not an attack, and 15.02 doesn't list it
        case RollKind::SecondaryDraw:  // D-129: not an attack, and 15.02 doesn't list it
        case RollKind::Reroll:  // D-149: a window's re-roll (stratagems.cpp)
        case RollKind::RuleTest:  // D-150: a triggered rule's rolls (triggered_rules.cpp)
        case RollKind::RuleMortalWounds:
        case RollKind::RuleRoll:
        case RollKind::FightOnDeath:  // D-153: after the attacks (unit_abilities.cpp)
        case RollKind::SetBackUp:     // M168b (D-175): at the end of the phase (long_tail.cpp)
        case RollKind::FightMove:     // M181 (D-198): before a pile-in or consolidation move (movement.cpp)
            break;
    }
    throw std::logic_error("attack flow: no " + std::string(roll_kind_name(roll)) + " roll is re-rolled here");
}

void describe_attack_roll(const GameState& state, RollKind roll, RollDiceInfo& info) {
    const AttackFlow& f = flow_of(state);
    switch (roll) {
        case RollKind::RandomAttacks:
        case RollKind::Hit:
        case RollKind::Wound: {
            const AttackBatch& batch = f.batches[f.rolling.value().batch];
            info.target = batch.target;
            if (roll == RollKind::RandomAttacks) {
                info.dice = random_attack_dice_count(batch.random_attacks);  // M102 (D-104): with [RAPID FIRE]'s X
                if (!batch.random_attacks.empty()) {
                    const RandomAttackDice& first = batch.random_attacks.front();
                    info.expression = to_string(first.attacks.is_fixed() && first.rapid_fire ? *first.rapid_fire
                                                                                              : first.attacks);
                }
            } else if (roll == RollKind::Hit) {
                info.dice = batch.attack_dice;
                info.need = batch.profile.skill;  // 05.01: BS or WS
            } else {
                info.dice = f.rolling->hits.value().hits() - f.automatic_wounds;  // 24.23: none for an automatic wound
                info.need = required_wound_roll(batch.profile.strength, target_toughness(state, unit_ref(state, batch.target)));
            }
            return;
        }
        case RollKind::Save: {
            const BatchInProgress& b = current_batch(f);
            info.target = f.batches[b.batch].target;
            info.dice = b.wounds;
            return;
        }
        case RollKind::Damage: {
            // D-096: one attack's random D (D-069), for the model the casualty order selects next.
            const BatchInProgress& b = current_batch(f);
            const AttackBatch& batch = f.batches[b.batch];
            info.target = batch.target;
            info.expression = to_string(batch.profile.damage);
            info.dice = batch.profile.damage.num_dice;
            info.model = plan_damage(state, f).model;
            return;
        }
        case RollKind::Hazard:
            info.dice = f.hazard_rolls;
            return;
        case RollKind::FeelNoPain: {
            // D-106: one damaging attack's (or critical wound's) wounds, for the model the casualty order selects.
            const BatchInProgress& b = current_batch(f);
            const DamagePlan plan = plan_damage(state, f);
            const Unit& target = unit_ref(state, f.batches[b.batch].target);
            info.target = target.id;
            info.dice = plan.wounds;
            info.model = plan.model;
            const Model* model = find_model(target, plan.model);
            const WoundOrigin origin = attack_wound_origin(f.batches[b.batch].profile, b.mortal);  // D-144 follow-up
            info.need = model != nullptr ? model_feel_no_pain(state, target, *model, origin)  // D-109
                                         : unit_feel_no_pain(state, target, origin);
            return;
        }
        case RollKind::SustainedHits: {
            // M102 (D-104): one roll of X per critical hit.
            const AttackBatch& batch = f.batches[f.rolling.value().batch];
            info.target = batch.target;
            info.dice = random_sustained_dice(batch.profile, f.rolling->hits.value());
            info.expression = to_string(random_sustained_hits(batch.profile).value());
            return;
        }
        case RollKind::Advance:
        case RollKind::Charge:
        case RollKind::BattleShock:
        case RollKind::Explosives:      // D-099: a stratagem's effect, not an attack
        case RollKind::CrushingImpact:
        case RollKind::MeleeAttacks:    // D-104: fight.cpp
        case RollKind::DeadlyDemise:    // D-106: unit_abilities.cpp
        case RollKind::DeadlyDemiseWounds:
        case RollKind::Surge:  // D-115: not an attack, and 15.02 doesn't list it
        case RollKind::Mobile:  // D-117: not an attack, and 15.02 doesn't list it
        case RollKind::RollOff:  // D-128: not an attack, and 15.02 doesn't list it
        case RollKind::SecondaryDraw:  // D-129
        case RollKind::Reroll:  // D-149: stratagems.cpp
        case RollKind::RuleTest:  // D-150: triggered_rules.cpp
        case RollKind::RuleMortalWounds:
        case RollKind::RuleRoll:
        case RollKind::FightOnDeath:  // D-153: unit_abilities.cpp
        case RollKind::SetBackUp:     // M168b (D-175): long_tail.cpp
        case RollKind::FightMove:     // M181 (D-198): movement.cpp
            return;
    }
}

// ---- 04.03 SelectAttackBatch ----

std::vector<GameAction> legal_for(const GameState& state, const decision::SelectAttackBatch&) {
    std::vector<GameAction> out;
    for (const std::size_t i : batch_options(state, flow_of(state))) {
        out.push_back(action::SelectAttackBatch{i});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::SelectAttackBatch& a) {
    const AttackFlow& f = flow_of(state);
    if (a.batch >= f.batches.size()) {
        return ValidationResult::failure("04.03: there is no attack batch " + std::to_string(a.batch));
    }
    if (f.batch_done[a.batch]) {
        return ValidationResult::failure("04.03: attack batch " + std::to_string(a.batch) +
                                         " has already been used to make attacks");
    }
    const auto options = batch_options(state, f);
    if (std::find(options.begin(), options.end(), a.batch) == options.end()) {
        if (f.current_target) {
            return ValidationResult::failure("04.03: resolve the remaining attacks against " +
                                             unit_label(*f.current_target) + " before selecting another enemy unit");
        }
        return ValidationResult::failure("04.03: attack batch " + std::to_string(a.batch) +
                                         " cannot be selected now");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::SelectAttackBatch& a, DiceSource&, Events& events) {
    select_batch(state, a.batch, events);
}

// ---- 05.03 DeclareAllocationOrder ----

std::vector<GameAction> legal_for(const GameState& state, const decision::DeclareAllocationOrder& d) {
    const AttackFlow& f = flow_of(state);
    const BatchInProgress& b = current_batch(f);
    std::vector<GameAction> out;
    for (auto& order : legal_allocation_orders(unit_ref(state, d.target), b.groups)) {
        out.push_back(action::DeclareAllocationOrder{d.target, std::move(order)});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::DeclareAllocationOrder& a) {
    const auto& d = std::get<decision::DeclareAllocationOrder>(state.pending->kind);
    if (a.target != d.target) {
        return ValidationResult::failure("05.03: the allocation order being declared is for " + unit_label(d.target) +
                                         ", not " + unit_label(a.target));
    }
    const BatchInProgress& b = current_batch(flow_of(state));
    if (auto reason = check_allocation_order(unit_ref(state, d.target), b.groups, a.order)) {
        return ValidationResult::failure(*reason);
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::DeclareAllocationOrder& a, DiceSource&, Events& events) {
    declare_order(state, a.order, events);
}

// ---- 05.04 OrderCasualties (D-013) ----

std::vector<GameAction> legal_for(const GameState&, const decision::OrderCasualties& d) {
    return {action::OrderCasualties{d.target, {}}};  // template: the priority is open
}

ValidationResult validate_details(const GameState& state, Side, const action::OrderCasualties& a) {
    const auto& d = std::get<decision::OrderCasualties>(state.pending->kind);
    // M61: 05.04 for an attack's save rolls, 06.02 for mortal wounds (decision_rule(state, ...)).
    const std::string rule(decision_rule(state, *state.pending));
    if (a.target != d.target) {
        return ValidationResult::failure(rule + ": casualties are being allocated in " + unit_label(d.target) +
                                         ", not " + unit_label(a.target));
    }
    if (a.priority.empty()) {
        return ValidationResult::failure(rule + ": the casualty order is empty; list every model in " +
                                         unit_label(d.target) + " (D-013)");
    }
    // M111 (D-113): a disembarking unit's hazard casualties are on the embarked unit (not on the battlefield).
    const Unit* casualties = find_unit_anywhere(state, d.target);
    if (casualties == nullptr) throw std::logic_error("attack flow: unknown " + unit_label(d.target));
    std::vector<ModelId> expected = model_ids(*casualties);
    std::vector<ModelId> given = a.priority;
    std::sort(expected.begin(), expected.end());
    std::sort(given.begin(), given.end());
    if (given != expected) {
        return ValidationResult::failure(rule + ": the casualty order must list every model in " +
                                         unit_label(d.target) + " exactly once (D-013)");
    }
    return ValidationResult::success();
}

// 24.38 (D-072): a [TWIN-LINKED] batch with a failed wound roll not yet re-rolled (M147, D-149: 01.05.02, a record's
// re-roll first) waits for its attacker's re-roll choice (attack_decision), with the rolls as they stand.
bool park_twin_linked_rerolls(GameState& state, std::size_t batch, const std::vector<int>& faces,
                              const std::vector<std::size_t>& rerolled) {
    AttackFlow& f = flow_of(state);
    const AttackBatch& b = f.batches.at(batch);
    if (!twin_linked(b.profile)) return false;
    const WoundRolls wounds =
        judge_wound_rolls(b.profile, target_toughness(state, unit_ref(state, b.target)), faces, f.automatic_wounds);
    const std::vector<std::size_t> failed = failed_wound_rolls(wounds);
    if (std::all_of(failed.begin(), failed.end(), [&rerolled](std::size_t i) {
            return std::find(rerolled.begin(), rerolled.end(), i) != rerolled.end();
        })) {
        return false;
    }
    f.rolling.reset();
    f.wound_rerolls = PendingWoundRerolls{batch, wounds, rerolled};  // 24.38: the attacker is asked (attack_decision)
    return true;
}

// M147 (D-149): the dice of an attack's hit or wound roll (or a save roll) that failed, as the roll's judge has them.
std::vector<std::size_t> failed_attack_dice(const GameState& state, RollKind roll, std::size_t batch,
                                            const std::vector<int>& faces) {
    std::vector<std::size_t> out;
    if (!state.flow.attack || batch >= state.flow.attack->batches.size()) return out;
    const AttackFlow& f = *state.flow.attack;
    const AttackBatch& b = f.batches[batch];
    switch (roll) {
        case RollKind::Hit: {
            const HitRolls hits = judge_hit_rolls(b.profile, b.attack_dice, faces);
            for (std::size_t i = 0; i < hits.rolls.size(); ++i) {
                if (hits.rolls[i].outcome == HitOutcome::Fail) out.push_back(i);
            }
            return out;
        }
        case RollKind::Wound:
            return failed_wound_rolls(judge_wound_rolls(b.profile, target_toughness(state, unit_ref(state, b.target)),
                                                        faces, f.automatic_wounds));
        case RollKind::Save: {
            // 05.04's check against the first allocation group in the order (D-149: the roll's failure as it stands
            // now, for listing the answers only).
            if (!f.current || !f.current->order) return out;
            const std::vector<AllocationGroup> groups = allocation_groups(*f.current);
            if (groups.empty()) return out;
            for (std::size_t i = 0; i < faces.size(); ++i) {
                if (check_save_roll(faces[i], groups.front(), b.profile.armour_penetration).outcome ==
                    SaveOutcome::InflictsDamage) {
                    out.push_back(i);
                }
            }
            return out;
        }
        default:
            return out;
    }
}

// M147 (D-149): the model a save roll is made for, when the current allocation group (05.04) is one model: the bearer of
// a rule re-rolling "a saving throw made for the bearer" (own decision: otherwise the roll is the unit's).
std::optional<ModelId> save_roll_model(const GameState& state) {
    if (!state.flow.attack || !state.flow.attack->current || !state.flow.attack->current->order) return std::nullopt;
    const AttackFlow& f = *state.flow.attack;
    const Unit* target = find_unit_anywhere(state, f.batches.at(f.current->batch).target);
    if (target == nullptr) return std::nullopt;
    for (const AllocationGroup& g : allocation_groups(*f.current)) {
        std::vector<ModelId> alive;
        for (const ModelId id : g.models) {
            if (find_model(*target, id) != nullptr) alive.push_back(id);  // a destroyed model is removed
        }
        if (alive.empty()) continue;
        if (alive.size() == 1) return alive.front();
        return std::nullopt;
    }
    return std::nullopt;
}

// ---- 24.38 RerollWoundRolls (D-072) ----

namespace {

const PendingWoundRerolls& pending_rerolls(const GameState& state) {
    const AttackFlow& f = flow_of(state);
    if (!f.wound_rerolls) {
        throw std::logic_error("attack flow: no wound rolls are waiting to be re-rolled");
    }
    return *f.wound_rerolls;
}

}  // namespace

std::vector<GameAction> legal_for(const GameState& state, const decision::RerollWoundRolls&) {
    // D-072 (a D-004 extension): every failed wound roll first, then none. Any other subset is valid too. M147 (D-149):
    // not the dice a record has re-rolled (01.05.02).
    const PendingWoundRerolls& p = pending_rerolls(state);
    std::vector<std::size_t> failed = failed_wound_rolls(p.rolls);
    std::erase_if(failed, [&p](std::size_t i) {
        return std::find(p.rerolled.begin(), p.rerolled.end(), i) != p.rerolled.end();
    });
    return {action::RerollWoundRolls{std::move(failed)}, action::RerollWoundRolls{}};
}

ValidationResult validate_details(const GameState& state, Side, const action::RerollWoundRolls& a) {
    const PendingWoundRerolls& p = pending_rerolls(state);
    const std::size_t n = p.rolls.rolls.size();
    ValidationResult r;
    std::vector<std::size_t> seen;
    for (const std::size_t i : a.indices) {
        if (i >= n) {
            r.reasons.push_back("24.38: there is no wound roll " + std::to_string(i) + "; attack batch " +
                                std::to_string(p.batch) + " made " + std::to_string(n) + " wound roll" +
                                (n == 1 ? "" : "s") + " (0 to " + std::to_string(n - 1) + ")");
        } else if (std::find(seen.begin(), seen.end(), i) != seen.end()) {
            r.reasons.push_back("D-011: wound roll " + std::to_string(i) +
                                " is listed twice; a dice can't be re-rolled more than once");
        } else if (std::find(p.rerolled.begin(), p.rerolled.end(), i) != p.rerolled.end()) {
            r.reasons.push_back("D-149: wound roll " + std::to_string(i) +
                                " has already been re-rolled (app 01.05.02: a dice is never re-rolled more than once)");
        }
        seen.push_back(i);
    }
    return r.reasons.empty() ? ValidationResult::success() : r;
}

void apply_details(GameState& state, Side, const action::RerollWoundRolls& a, DiceSource& dice, Events& events) {
    AttackFlow& f = flow_of(state);
    PendingWoundRerolls p = pending_rerolls(state);
    f.wound_rerolls.reset();
    const AttackBatch& batch = f.batches[p.batch];
    std::vector<WoundReroll> rerolls = reroll_wound_rolls(dice, batch.profile, p.rolls, a.indices);  // D-011
    std::vector<std::size_t> rerolled = p.rerolled;  // M147 (D-149): with a record's re-rolls before
    for (const WoundReroll& r : rerolls) {
        rerolled.insert(std::upper_bound(rerolled.begin(), rerolled.end(), r.index), r.index);
    }
    events.push_back(event::WoundRollsRerolled{p.batch, std::move(rerolls), p.rolls});
    std::vector<int> faces;
    for (const WoundRoll& r : p.rolls.rolls) faces.push_back(r.unmodified);
    // D-096: then 15.02's window, with the dice Twin-linked re-rolled out of reach (01.05.02). M147 (D-149): the records'
    // mandatory re-rolls came before Twin-linked's choice.
    open_roll_window(state, RollKind::Wound, f.attacker, p.batch, faces, std::move(rerolled), events);
}

// ---- 24.28 SelectPrecisionGroup (D-103) ----

std::vector<GameAction> legal_for(const GameState& state, const decision::SelectPrecisionGroup&) {
    // One answer per visible CHARACTER model, then none (any of them is valid).
    const AttackFlow& f = flow_of(state);
    std::vector<GameAction> out;
    for (const ModelId id : precision_options(state, f, current_batch(f))) {
        out.push_back(action::SelectPrecisionGroup{id});
    }
    out.push_back(action::SelectPrecisionGroup{std::nullopt});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::SelectPrecisionGroup& a) {
    if (!a.character) return ValidationResult::success();  // "the active player can select": none is allowed
    const AttackFlow& f = flow_of(state);
    const BatchInProgress& b = current_batch(f);
    const std::vector<ModelId> options = precision_options(state, f, b);
    if (std::find(options.begin(), options.end(), *a.character) == options.end()) {
        const UnitId target = f.batches[b.batch].target;
        return ValidationResult::failure("24.28: model " + std::to_string(a.character->v) + " is not a CHARACTER model of " +
                                         unit_label(target) + " that one of the attacking models can see");
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::SelectPrecisionGroup& a, DiceSource&, Events& events) {
    AttackFlow& f = flow_of(state);
    BatchInProgress& b = *f.current;
    b.precision_decided = true;
    b.precision = a.character;
    events.push_back(event::PrecisionGroupSelected{f.attacker, f.batches[b.batch].target, a.character});
}

// ---- 24.23 ChooseAutomaticWounds (M102, D-104) ----

std::vector<GameAction> legal_for(const GameState& state, const decision::ChooseAutomaticWounds& d) {
    // Every count, from all of the critical hits down to none.
    const AttackFlow& f = flow_of(state);
    std::vector<GameAction> out;
    for (int n = f.rolling.value().hits.value().critical_hits(); n >= 0; --n) {
        out.push_back(action::ChooseAutomaticWounds{d.attacker, n});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::ChooseAutomaticWounds& a) {
    const AttackFlow& f = flow_of(state);
    if (a.attacker != f.attacker) {
        return ValidationResult::failure("24.23: the attacking unit is " + unit_label(f.attacker) + ", not " +
                                         unit_label(a.attacker));
    }
    const int critical = f.rolling.value().hits.value().critical_hits();
    if (a.automatic < 0 || a.automatic > critical) {
        return ValidationResult::failure("24.23: the batch scored " + std::to_string(critical) +
                                         " critical hits, so 0 to " + std::to_string(critical) +
                                         " of them can wound automatically, not " + std::to_string(a.automatic));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::ChooseAutomaticWounds& a, DiceSource&, Events& events) {
    AttackFlow& f = flow_of(state);
    BatchRolls& r = rolling_of(f);
    r.lethal_chosen = true;
    f.automatic_wounds = a.automatic;  // 24.23: no wound roll is made for them
    events.push_back(event::AutomaticWoundsChosen{f.attacker, r.batch, a.automatic, r.hits.value().critical_hits()});
}

// ---- 04.03.03 RetargetAttacks (D-093) ----

std::vector<GameAction> legal_for(const GameState& state, const decision::RetargetAttacks&) {
    // D-004: one answer per enemy unit that some lost weapon can target (every such weapon given that unit), then
    // none. Any other combination of each weapon's options is valid too.
    const AttackFlow& f = flow_of(state);
    const std::vector<std::size_t> lost = lost_selections(state, f);
    std::vector<std::vector<UnitId>> options;
    for (const std::size_t i : lost) options.push_back(retarget_options(state, f, i));
    std::vector<GameAction> out;
    for (const Unit& u : state.units) {
        action::RetargetAttacks a;
        for (std::size_t k = 0; k < lost.size(); ++k) {
            if (std::find(options[k].begin(), options[k].end(), u.id) != options[k].end()) {
                a.retargets.push_back(AttackRetarget{lost[k], u.id});
            }
        }
        if (!a.retargets.empty()) out.push_back(std::move(a));
    }
    out.push_back(action::RetargetAttacks{});
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::RetargetAttacks& a) {
    const AttackFlow& f = flow_of(state);
    const std::vector<std::size_t> lost = lost_selections(state, f);
    ValidationResult r;
    std::vector<std::size_t> seen;
    for (const AttackRetarget& t : a.retargets) {
        const std::string what = "weapon selection " + std::to_string(t.selection);
        if (std::find(lost.begin(), lost.end(), t.selection) == lost.end()) {
            r.reasons.push_back("D-093: " + what + " is not waiting on a target that is gone; only those weapons "
                                "select new targets (04.03.03)");
            continue;
        }
        if (std::find(seen.begin(), seen.end(), t.selection) != seen.end()) {
            r.reasons.push_back("D-093: " + what + " is given a new target more than once");
            continue;
        }
        seen.push_back(t.selection);
        const std::vector<UnitId> options = retarget_options(state, f, t.selection);
        if (std::find(options.begin(), options.end(), t.target) == options.end()) {
            r.reasons.push_back("D-093: " + unit_label(t.target) + " is not an eligible target for " + what +
                                (f.context.type == AttackType::Fighting
                                     ? " (04.02: an enemy unit its model is engaged with)"
                                     : " (04.02: an enemy unit it could select now)"));
        }
    }
    return r.reasons.empty() ? ValidationResult::success() : r;
}

void apply_details(GameState& state, Side, const action::RetargetAttacks& a, DiceSource&, Events& events) {
    AttackFlow& f = flow_of(state);
    std::vector<AttackRetarget> retargets = a.retargets;
    std::sort(retargets.begin(), retargets.end(),
              [](const AttackRetarget& x, const AttackRetarget& y) { return x.selection < y.selection; });
    // The new Select Targets facts, recorded before anything is rolled (04.02).
    std::vector<WeaponSelection> fresh;
    std::vector<std::size_t> moved;
    for (const AttackRetarget& t : retargets) {
        fresh.push_back(retargeted(state, f, f.selections[t.selection], t.target));
        moved.push_back(t.selection);
    }
    // M158 (D-164): the new targets are selected for attacks this phase too (D-093: retargeting selects targets).
    if (records_in_play(state)) mark_targeted(state, fresh);
    // The batches whose target is gone are done; the weapons not given a new target are lost (D-069: a random A
    // unrolled).
    for (std::size_t i = 0; i < f.batches.size(); ++i) {
        if (f.batch_done[i] || !target_gone(state, f.batches[i])) continue;
        f.batch_done[i] = true;
        int dice = 0;
        bool dropped = false;
        std::vector<RandomAttackDice> random;
        for (const std::size_t s : f.batches[i].selections) {
            if (std::find(moved.begin(), moved.end(), s) != moved.end()) continue;
            dropped = true;
            std::optional<WeaponProfile> wp;  // M148 (D-150): with the records' modifiers of its A
            if (records_in_play(state)) {
                const Unit& attacker = unit_ref(state, f.attacker);
                const WeaponProfile& base = selected_profile(state, f.selections[s]);
                if (const Model* m = find_model(attacker, f.selections[s].attacker); m != nullptr) {
                    if (auto modified = record_weapon_attacks(state, attacker, *m, base)) {
                        wp = base;
                        wp->attacks = *modified;
                    }
                }
            }
            const SelectionDice d =
                selection_dice(wp ? *wp : selected_profile(state, f.selections[s]), f.selections[s], f.context);
            dice += d.dice;
            if (d.random) random.push_back(RandomAttackDice{s, f.selections[s].attacker, *d.random, d.bonus});
        }
        if (dropped) {
            events.push_back(event::AttacksLost{f.batches[i].target, i, dice, std::move(random)});
        }
    }
    if (retargets.empty()) return;
    // 04.03 / D-006: the moved weapons gathered into new batches, appended (earlier batch indices stay).
    std::vector<AttackBatch> batches = gather_attack_batches(state, fresh, f.context);
    for (AttackBatch& b : batches) {
        for (std::size_t& s : b.selections) s = moved[s];
        for (RandomAttackDice& r : b.random_attacks) r.selection = moved[r.selection];
    }
    for (std::size_t k = 0; k < moved.size(); ++k) f.selections[moved[k]] = fresh[k];  // fresh is moved into the event
    const std::size_t first = f.batches.size();
    f.batches.insert(f.batches.end(), batches.begin(), batches.end());
    f.batch_done.resize(f.batches.size(), false);
    // M168b (D-175, Codex review): the new targets' targeted rules (Formless Horror) come before these attacks, and the
    // attacking unit's own for a weapon's new target (M209, D-239: Tremor Quake).
    const std::vector<WeaponSelection> selected = records_in_play(state) ? fresh : std::vector<WeaponSelection>{};
    const UnitId attacker = f.attacker;
    events.push_back(event::AttacksRetargeted{f.attacker, std::move(retargets), std::move(fresh), first, std::move(batches)});
    if (!selected.empty()) (void)fire_retargeted(state, attacker, selected, events);
}

void apply_details(GameState& state, Side, const action::OrderCasualties& a, DiceSource& dice, Events& events) {
    if (const DisembarkInProgress* d = current_disembark(state); d != nullptr && d->pending_mortal_wounds > 0) {
        resolve_disembark_casualties(state, a.priority, events);  // 06.02 (D-113: 18.04 Combat, 18.05 hazards)
    } else if (deadly_demise_in_progress(state)) {
        resolve_deadly_demise_casualties(state, a.target, a.priority, events);  // 06.02 (D-106: 24.08)
    } else if (state.flow.effect) {
        resolve_effect_casualties(state, a.target, a.priority, events);  // 06.02 (D-099: 15.05, 15.06)
    } else if (rule_casualties_pending(state)) {
        resolve_rule_casualties(state, a.priority, events);  // 06.02 (D-150: a triggered rule's mortal wounds)
    } else if (state.flow.attack && state.flow.attack->pending_mortal_wounds > 0) {
        resolve_attack_mortal_wounds(state, a.priority, events);  // 06.02 ([HAZARDOUS] hazards, 24.15)
    } else if (state.flow.attack) {
        AttackFlow& f = *state.flow.attack;
        BatchInProgress& b = *f.current;
        // D-106: with Feel No Pain (24.12) each damaging attack waits for its roll, as a random D does. D-144 follow-up:
        // a Feel No Pain that applies to these wounds (a normal attack's, or 24.10's mortal wounds).
        const WoundOrigin origin = attack_wound_origin(f.batches[b.batch].profile, b.mortal);
        // M148 (D-150): an attack allocation a rule can answer (Resilient Organism) also waits, attack by attack.
        if (f.batches[b.batch].profile.damage.is_fixed() && !unit_feel_no_pain(state, unit_ref(state, a.target), origin) &&
            (b.mortal || !allocation_rule_possible(state, unit_ref(state, a.target)))) {
            if (b.mortal) {
                resolve_devastating(state, a.priority, dice_roller(dice), {}, events);  // 24.10 / 06.02 (D-101)
            } else {
                resolve_casualties(state, a.priority, dice_roller(dice), {}, events);  // 05.04
            }
        } else {
            b.priority = a.priority;  // D-096: each attack's random D waits for the attacker's Damage roll (D-069)
        }
    } else {
        resolve_move_mortal_wounds(state, a.priority, events);  // 06.02 (Desperate Escape hazards)
    }
}

namespace {

void check_begin_preconditions(const GameState& state, UnitId attacker, const AttackContext& context,
                               const std::vector<WeaponSelection>& selections) {
    const bool fighting = context.type == AttackType::Fighting;
    const Stage expected = fighting ? Stage::Fight : Stage::Shoot;
    // 12.08: a unit forced to fight by an Engaging Consolidation fights in the Consolidate step. D-097: 15.08 Fire
    // Overwatch's unit shoots using snap shooting at the end of the opponent's Movement phase.
    // M168b (D-175): a rule's unit shoots "as if it were your Shooting phase" in the opponent's (Guns Blazing). M207
    // (D-237): in any phase (Counterstrategist, at the end of the opponent's Movement phase).
    const bool by_rule = !fighting && state.flow.rule_shooter && state.flow.rule_shooter->unit == attacker;
    if (state.flow.stage != expected && !(fighting && state.flow.stage == Stage::Consolidate) && !context.snap_shooting &&
        !by_rule) {
        throw std::logic_error("begin_attacks: attacks are made in the " + std::string(stage_name(expected)) +
                               " step");
    }
    const bool selected_to_fight = fighting && state.flow.activation &&
                                   state.flow.activation->unit == attacker &&
                                   state.flow.activation->kind == ActivationKind::Fight;
    if (state.flow.attack || (state.flow.activation && !selected_to_fight)) {
        throw std::logic_error("begin_attacks: another unit is already selected");
    }
    const Unit* unit = state.find_unit(attacker);
    if (unit == nullptr || is_destroyed(*unit)) {
        throw std::logic_error("begin_attacks: the attacking unit is not on the battlefield");
    }
    if (context.type == AttackType::Shooting && unit->side != turn_side(state) && !context.snap_shooting && !by_rule) {
        throw std::logic_error("begin_attacks: 10.02 the active player shoots with their own units");
    }
    for (const WeaponSelection& s : selections) {
        if (find_model(*unit, s.attacker) == nullptr) {
            throw std::logic_error("begin_attacks: model " + std::to_string(s.attacker.v) +
                                   " is not in the attacking unit");
        }
        const Unit* target = state.find_unit(s.target);
        if (target == nullptr || (target->side == unit->side && !s.no_target)) {  // M210 (D-240): a Plasma Warhead's too
            throw std::logic_error("begin_attacks: the target of every weapon must be an enemy unit");
        }
    }
}

}  // namespace

void start_attacks(GameState& state, UnitId attacker, const AttackContext& context,
                   std::vector<WeaponSelection> selections, Events& events, ShootingType shooting_type) {
    check_begin_preconditions(state, attacker, context, selections);
    // M168b (D-175): a rule's unit shoots now; its rule's shooting (and its only target) lasts until these attacks are
    // resolved (Codex review: 04.03.03's new targets).
    AttackFlow f;
    f.attacker = attacker;
    f.context = context;
    f.batches = gather_attack_batches(state, selections, context);  // 04.03, D-006
    f.batch_done.assign(f.batches.size(), false);
    f.hazard_rolls = hazardous_weapons_selected(state, selections);  // 24.15: counted at Select Weapons
    f.hazard_modifiers = hazardous_weapon_modifiers(state, selections);  // M174b (D-189, RR1)
    spend_one_shot_weapons(state, selections);                       // 24.26 (M100, D-102): its one use
    if (context.type == AttackType::Shooting && shot_targets_read(state)) {
        // M168b (D-175): the targets as they are now, for a has_shot rule reading "targeted" (Guns Blazing).
        for (const WeaponSelection& sel : selections) {
            const Unit* target = state.find_unit(sel.target);
            if (target == nullptr || sel.no_target || std::any_of(f.targeted.begin(), f.targeted.end(),
                                                 [&](const Unit& x) { return x.id == sel.target; })) {
                continue;
            }
            f.targeted.push_back(*target);
        }
    }
    f.selections = std::move(selections);
    f.shooting_type = shooting_type;  // D-093: new targets (04.03.03) must fit it too
    watch_surges(state, f);           // M113 (D-115): 21.01, only in a game with surge rules
    events.push_back(event::AttackBatchesGathered{attacker, f.batches, f.context});

    // 01.03: the attacking unit's controlling player is active until its attacks are resolved.
    state.flow.activation =
        Activation{attacker, context.type == AttackType::Shooting ? ActivationKind::Shoot : ActivationKind::Fight};
    state.flow.attack = std::move(f);
}

}  // namespace detail

std::vector<GameEvent> begin_attacks(GameState& state, DiceSource& dice, UnitId attacker,
                                     const AttackContext& context, std::vector<WeaponSelection> selections) {
    detail::Events events;
    state.pending.reset();
    detail::start_attacks(state, attacker, context, std::move(selections), events);
    detail::advance(state, dice, events);
    detail::roll_through(state, dice, events);  // D-095: every roll made at once, as apply_action
    return events;
}

std::vector<RetargetChoice> retarget_choices(const GameState& state) {
    std::vector<RetargetChoice> out;
    if (!state.flow.attack) return out;
    for (const std::size_t i : detail::lost_selections(state, *state.flow.attack)) {
        out.push_back(RetargetChoice{i, detail::retarget_options(state, *state.flow.attack, i)});
    }
    return out;
}

std::vector<GameEvent> begin_attacks(GameState& state, UnitId attacker, const AttackContext& context,
                                     std::vector<WeaponSelection> selections) {
    SeededDice dice(state.dice);
    return begin_attacks(state, dice, attacker, context, std::move(selections));
}

}  // namespace wh40k::core
