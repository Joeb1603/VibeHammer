#include "core/rules/record_stratagems.hpp"

#include <algorithm>
#include <limits>
#include <span>

#include "core/geometry/distance.hpp"
#include "core/geometry/units.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/fight.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/deployment.hpp"
#include "core/state/game_state.hpp"
#include "core/state/queries.hpp"
#include "core/state/reserves.hpp"
#include "core/state/transports.hpp"

namespace wh40k::core {

bool set_up_listed(const std::vector<RecordSetUp>& listed, RecordSetUp how) {
    return std::any_of(listed.begin(), listed.end(), [how](RecordSetUp x) {
        return x == how || (x == RecordSetUp::Reserves && how == RecordSetUp::DeepStrike);
    });
}

namespace {

template <typename T>
bool contains(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}

// The engine's wording (engine/internal.hpp's side_label and unit_label).
std::string side_label(Side side) { return side == Side::A ? "Side A" : "Side B"; }
std::string unit_label(UnitId id) { return "unit " + std::to_string(id.v); }

Side turn_of(const GameState& state) {
    return state.flow.turn_in_round == 0 ? state.first_turn : opponent(state.first_turn);  // 07.02
}

bool phase_is(RecordPhase p, Stage stage) {
    switch (p) {
        case RecordPhase::Any: return true;
        case RecordPhase::Command: return phase_of(stage) == Phase::Command;
        case RecordPhase::Movement: return phase_of(stage) == Phase::Movement;
        case RecordPhase::Shooting: return phase_of(stage) == Phase::Shooting;
        case RecordPhase::Charge: return phase_of(stage) == Phase::Charge;
        case RecordPhase::Fight: return phase_of(stage) == Phase::Fight;
    }
    return false;
}

bool player_is(RecordPlayer p, Side side, Side turn) {
    switch (p) {
        case RecordPlayer::Any: return true;
        case RecordPlayer::Self: return side == turn;
        case RecordPlayer::Opponent: return side != turn;
    }
    return false;
}

// The WHEN's phase and player: one of its listed phases with that phase's player (M168, D-174: a listed phase's own,
// else the WHEN's).
bool phase_and_player_match(const RecordOn& o, Stage stage, Side side, Side turn) {
    if (o.phases.empty()) return phase_is(o.phase, stage) && player_is(o.player, side, turn);
    for (std::size_t i = 0; i < o.phases.size(); ++i) {
        const RecordPlayer p = i < o.phase_players.size() && o.phase_players[i] != RecordPlayer::Any ? o.phase_players[i]
                                                                                                      : o.player;
        if (phase_is(o.phases[i], stage) && player_is(p, side, turn)) return true;
    }
    return false;
}

bool attached_to(const ArmyRulesState& ar, std::uint32_t record, Side side) {
    return std::any_of(ar.attachments.begin(), ar.attachments.end(),
                       [record, side](const RecordAttachment& a) { return a.record == record && a.side == side; });
}

const Unit* on_field(const GameState& state, UnitId id) {
    const Unit* u = state.find_unit(id);
    return u != nullptr && !is_destroyed(*u) ? u : nullptr;
}

bool any_source_in(const Unit& unit, const RecordAttachment& a) {
    if (a.models.empty()) return true;
    return std::any_of(unit.models.begin(), unit.models.end(),
                       [&a](const Model& m) { return contains(a.models, m.id); });
}

// The rule's use (01.03.01): 15.01.01's rules are used "once per battle round" by "one unit (model) from your army":
// one use for the army (own decision, D-151). M178 (D-195, F8): a "limit_for": "unit" change's are each unit's, by the
// use's target (`targets`: the use's; none, for an upper bound of the changes left: not spent).
bool cost_rule_spent(const GameState& state, const RuleBlockRef& ref, Side side, std::span<const UnitId> targets = {}) {
    const bool per_unit = state.army_rules->records[ref.record].effects[ref.effect].limit_unit;
    return std::any_of(state.rule_uses.begin(), state.rule_uses.end(), [&](const RuleUse& u) {
        if (u.record != ref.record || u.effect != ref.effect || u.side != side || u.option) return false;
        return per_unit ? u.unit && std::find(targets.begin(), targets.end(), *u.unit) != targets.end() : !u.unit;
    });
}

// Whether `target` is "its unit" (Lord of Chaos: the rule's unit) or within the filter's range of one of the rule's
// models (Will of the Hive Mind: a friendly TYRANIDS unit within 12" of that model).
bool cost_rule_reaches(const GameState& state, const ArmyRulesState& ar, std::uint32_t record, const RecordEffect& e,
                       Side side, const Unit& target) {
    const RecordUnitFilter* f = e.trigger && e.trigger->units ? &*e.trigger->units : nullptr;
    if (e.cost_any_target) {
        // M177 (D-193, F2): whatever the use targets, while a unit holding the rule is on the battlefield: the rule's
        // unit (a source model left), or for an army's rule (a detachment rule's "Friendly AETHON SHAAN units have
        // ...") a unit of its side of the trigger's "units".
        for (const RecordAttachment& a : ar.attachments) {
            if (a.record != record || a.side != side) continue;
            if (a.unit) {
                const Unit* holder = on_field(state, *a.unit);
                // The review (D-193): the trigger's "units" read on the holder too.
                if (holder != nullptr && any_source_in(*holder, a) &&
                    (f == nullptr || record_unit_matches(state, *f, side, *holder))) {
                    return true;
                }
                continue;
            }
            for (const Unit& u : state.units) {
                if (u.side == side && !is_destroyed(u) && (f == nullptr || record_unit_matches(state, *f, side, u))) {
                    return true;
                }
            }
        }
        return false;
    }
    const bool its_unit = f == nullptr || f->within_in == 0;
    if (f != nullptr && !its_unit && !record_unit_matches(state, *f, side, target)) return false;
    const bool enhancement = ar.records[record].key.kind == RuleKind::Enhancement;
    for (const RecordAttachment& a : ar.attachments) {
        if (a.record != record || a.side != side || !a.unit) continue;
        const Unit* holder = on_field(state, *a.unit);
        // Codex on PR 122 (D-171): "its unit" in Strategic Reserves too (Synaptic Strategy's and Infernal Fulgurite's
        // Rapid Ingress targets a unit in reserves, 15.07); a range is measured on the battlefield only.
        if (holder == nullptr && its_unit) holder = find_in_reserves(state, *a.unit);
        if (holder == nullptr || !any_source_in(*holder, a)) continue;
        if (its_unit) {
            if (holder->id != target.id) continue;  // "its unit is targeted"
            if (f == nullptr) return true;
            // Codex on PR 122 (D-171): an enhancement's condition is its bearer's ("while the bearer is within 6\" of
            // ...": Instinctive Defense), measured from the bearer, not its whole unit.
            std::vector<ModelId> own;
            if (enhancement && !a.models.empty()) {
                for (const Model& m : holder->models) {
                    if (contains(a.models, m.id)) own.push_back(m.id);
                }
            }
            if (record_unit_matches_from(state, *f, side, target, own)) return true;
            continue;
        }
        if (on_field(state, target.id) == nullptr) continue;
        const float range = inches_to_mm(static_cast<float>(f->within_in));
        for (const Model& m : holder->models) {
            if (!a.models.empty() && !contains(a.models, m.id)) continue;
            const std::optional<float> d = model_distance_to_unit(pose_of(m), target);
            if (d && within(*d, range)) return true;
        }
    }
    return false;
}

std::string label_of(const GameState& state, Stratagem s) { return stratagem_label(state, s); }

}  // namespace

std::optional<WindowTiming> trigger_timing(RecordTrigger t) {
    switch (t) {
        case RecordTrigger::StartOfBattleRound: return WindowTiming::StartOfBattleRound;
        case RecordTrigger::StartOfTurn: return WindowTiming::StartOfTurn;
        case RecordTrigger::EndOfTurn: return WindowTiming::EndOfTurn;
        case RecordTrigger::StartOfPhase: return WindowTiming::StartOfPhase;
        case RecordTrigger::EndOfPhase: return WindowTiming::EndOfPhase;
        case RecordTrigger::CommandPhase: return WindowTiming::CommandAbilities;
        case RecordTrigger::SelectedToShoot: return WindowTiming::AfterSelectedToShoot;
        case RecordTrigger::SelectedToFight: return WindowTiming::AfterSelectedToFight;
        case RecordTrigger::HasShot: return WindowTiming::AfterShooting;
        case RecordTrigger::Destroyed: return WindowTiming::AfterDestroyed;
        case RecordTrigger::AttackAllocated: return WindowTiming::AttackAllocated;
        case RecordTrigger::TargetsSelected: return WindowTiming::AfterTargetsSelected;
        case RecordTrigger::EndsMove: return WindowTiming::AfterMoveEnded;  // M150 (D-152)
        case RecordTrigger::HasFought: return WindowTiming::AfterFighting;  // M159 (D-165)
        case RecordTrigger::DestroysUnit: return WindowTiming::AfterDestroys;  // M159 (D-165)
        case RecordTrigger::DestroysModel: return WindowTiming::AfterDestroysModel;  // M159 (D-165)
        case RecordTrigger::DeadlyDemise: return WindowTiming::BeforeDeadlyDemise;  // M168 (D-174)
        case RecordTrigger::ModelDestroyed: return WindowTiming::AfterModelDestroyed;  // M159 (D-165)
        case RecordTrigger::SetUp: return WindowTiming::AfterSetUp;  // M159 (D-165)
        case RecordTrigger::DeclaresCharge: return WindowTiming::AfterChargeDeclared;  // M159 (D-165)
        case RecordTrigger::SelectedToMove: return WindowTiming::AfterSelectedToMove;  // M159 (D-165)
        case RecordTrigger::ReinforcementsStep: return WindowTiming::StartOfMoveUnits;  // M159 (D-165)
        case RecordTrigger::TestTaken: return WindowTiming::AfterTest;  // M159 (D-165)
        case RecordTrigger::Targeted: return WindowTiming::AfterTargeted;  // M159 (D-165)
        case RecordTrigger::EndsChargeMove: return WindowTiming::AfterChargeMove;  // M159 (D-165)
        case RecordTrigger::SuffersMortalWounds: return WindowTiming::BeforeMortalWounds;  // M168b (D-175)
        case RecordTrigger::MakesSurgeMove: return WindowTiming::BeforeSurge;              // M168b (D-175)
        case RecordTrigger::EndsAnyMove: return WindowTiming::AfterMoveEnded;              // M168b (D-175)
        case RecordTrigger::SelectsChargeTargets: return WindowTiming::AfterChargeTargetsSelected;  // M174 (D-187)
        case RecordTrigger::RuleUsed:
        case RecordTrigger::ShootStep:
        case RecordTrigger::StratagemTargets:
        case RecordTrigger::ConsolidateStep:  // M150 (D-152): at the Consolidate decision, no window
        case RecordTrigger::Deployed:         // M150 (D-152): the Redeploy stage's mandatory rules
        case RecordTrigger::PileInStep:       // M181 (D-198, F1): at the Pile In decision, no window
        case RecordTrigger::OpponentGainsCp:  // M181 (D-198, F6): a rule's (no stratagem)
            break;
    }
    return std::nullopt;
}

const RuleRecord* faction_stratagem_record(const GameState& state, Stratagem s) {
    const std::optional<std::uint32_t> ri = stratagem_record(s);
    if (!ri || !state.army_rules || *ri >= state.army_rules->records.size()) return nullptr;
    const RuleRecord& r = state.army_rules->records[*ri];
    return r.stratagem ? &r : nullptr;
}

std::vector<Stratagem> faction_stratagems(const GameState& state, Side side) {
    std::vector<Stratagem> out;
    if (!records_in_play(state)) return out;
    const ArmyRulesState& ar = *state.army_rules;
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        if (ar.records[ri].stratagem && attached_to(ar, ri, side)) out.push_back(record_stratagem(ri));
    }
    return out;
}

bool has_faction_stratagem_on(const GameState& state, Side side, RecordTrigger t) {
    if (!records_in_play(state)) return false;
    const ArmyRulesState& ar = *state.army_rules;
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        const RuleRecord& r = ar.records[ri];
        if (r.stratagem && contains(r.stratagem->when.on, t) && attached_to(ar, ri, side)) return true;
    }
    return false;
}

std::string stratagem_label(const GameState& state, Stratagem s) {
    const std::optional<std::uint32_t> ri = stratagem_record(s);
    if (!ri) return std::string(stratagem_name(s));
    if (faction_stratagem_record(state, s) == nullptr) return "stratagem " + std::to_string(*ri);
    return record_name(state, *ri);
}

int stratagem_base_cost(const GameState& state, Stratagem s, std::optional<StratagemMode> mode) {
    if (is_core_stratagem(s)) return stratagem_use_cost(s, mode);
    const RuleRecord* r = faction_stratagem_record(state, s);
    return r != nullptr ? r->stratagem->cp : 0;
}

bool positional_filter(const RecordUnitFilter& f) {
    const auto any = [](const std::vector<RecordUnitFilter>& v) {
        return std::any_of(v.begin(), v.end(), [](const RecordUnitFilter& x) { return positional_filter(x); });
    };
    return f.objective || f.opponent_zone_in != 0 || f.edge_in != 0 || !f.near.empty() || !f.in_aura.empty() ||
           !f.objective_chosen.empty() || !f.near_marker.empty() || f.terrain_area.has_value() || f.hidden.has_value() ||
           !f.visible_to.empty() || !f.objective_state.empty() || any(f.any_of) || any(f.all_of) || any(f.none_of) ||
           // M181b (D-199, W2): a TRANSPORT within range, and the parts that read its models without a position.
           f.embark_within_in != 0 || !f.has_ability.empty() || !f.equipped_with.empty() || !f.has_models.empty() ||
           f.at_least_models != 0 || !f.every_other.empty() || f.led || f.attached.has_value();
}

std::optional<std::string> faction_when_problem(const GameState& state, Side side, Stratagem s,
                                                const StratagemMoment& moment) {
    const RuleRecord* r = faction_stratagem_record(state, s);
    const std::string name = label_of(state, s);
    if (r == nullptr || !attached_to(*state.army_rules, *stratagem_record(s), side)) {
        return "15.01: " + side_label(side) + " has no stratagem " + name + " (its detachments' stratagems, D-147)";
    }
    const RecordOn& o = r->stratagem->when;
    const RecordTrigger on = o.on.front();
    const std::string when = "15.01 (D-151): " + name + "'s WHEN is not now";
    const bool pile_in = std::find(o.on.begin(), o.on.end(), RecordTrigger::PileInStep) != o.on.end();
    const bool consolidates = std::find(o.on.begin(), o.on.end(), RecordTrigger::ConsolidateStep) != o.on.end();
    if (on == RecordTrigger::ShootStep) {
        if (!moment.shoot_step) return when + " (your Shooting phase, before a unit is selected to shoot)";
    } else if (pile_in || consolidates) {
        // M150 (D-152): "just before a unit from your army Consolidates": at the Consolidate decision. M181 (D-198,
        // F1): "selected to make a pile-in move": at the Pile In decision (DEVOUT PUSH: either).
        if (!(pile_in && moment.pile_in_step) && !(consolidates && moment.consolidate_step)) {
            return when + (pile_in && consolidates ? " (as one of your units piles in or Consolidates)"
                           : pile_in              ? " (as one of your units is selected to pile in)"
                                                  : " (just before one of your units Consolidates)");
        }
    } else if (moment.shoot_step || moment.consolidate_step || moment.pile_in_step ||
               std::none_of(o.on.begin(), o.on.end(),  // M162 (D-168): "selected to shoot or fight": either
                            [&](RecordTrigger t) { return moment.timing == trigger_timing(t); })) {
        return when;
    }
    if (!phase_and_player_match(o, state.flow.stage, side, turn_of(state))) return when;
    // M168b (D-175): "from the second battle round onwards", "during the first or second battle round".
    if ((o.from_round != 0 && state.flow.battle_round < o.from_round) ||
        (o.to_round != 0 && state.flow.battle_round > o.to_round)) {
        return when;
    }
    if (o.units) {
        const Unit* u = moment.unit ? find_unit_anywhere(state, *moment.unit) : nullptr;
        if (u == nullptr) return when;
        // M176 (D-192, F11): a destroyed unit has no models left: "a friendly unit within range of an objective is
        // destroyed" is measured from its last model as it was (D-165: destroyed measured to the last model).
        if (moment.timing == WindowTiming::AfterDestroyed && is_destroyed(*u) && moment.last_model &&
            positional_filter(*o.units)) {
            Unit as_it_stood = *u;
            as_it_stood.models.push_back(*moment.last_model);
            if (!record_unit_matches(state, *o.units, side, as_it_stood)) return when;
        } else if (!record_unit_matches(state, *o.units, side, *u)) {
            return when;
        }
    }
    // M150 (D-152): "just after an enemy unit ends a Normal, Advance or Fall Back move".
    // M176 (D-192): the moves are a selected_to_move or ends_move moment's; a WHEN that also names declares_charge ("a
    // normal/advance/charge move": No Barrier to Retribution) holds at a charge declaration, which has no move type.
    const bool of_a_move =
        moment.timing == WindowTiming::AfterSelectedToMove || moment.timing == WindowTiming::AfterMoveEnded;
    if (!o.moves.empty() && of_a_move && (!moment.move || !contains(o.moves, *moment.move))) return when;
    // M176 (D-192, F9): "is destroyed by an enemy unit": the window's destroyer (an enemy unit of the destroyed one).
    if (o.by_enemy && moment.hit.empty()) return when + " (destroyed by an enemy unit)";
    // M159 (D-165): a set-up's kind and a test's outcome.
    if (!o.how.empty() && (!moment.how || !set_up_listed(o.how, *moment.how))) return when;
    if (o.battle_shock_tests && moment.battle_shock != o.battle_shock_tests) return when;
    if (o.passed && moment.passed != o.passed) return when;
    // M162 (D-168): "just after a unit from your army destroys an enemy CHARACTER unit": the victim's keywords.
    if (o.victim) {
        const Unit* v = moment.victim ? find_unit_anywhere(state, *moment.victim) : nullptr;
        if (v == nullptr || !record_unit_matches(state, *o.victim, side, *v)) return when;
    }
    return std::nullopt;
}

namespace {

// A unit that can be one of several targets: within the TARGET's aura (D-151), of its "count"'s units (M165, D-171).
bool several_ok(const GameState& state, Side side, const RecordTarget& t, UnitId id) {
    const Unit* u = find_unit_anywhere(state, id);
    if (u == nullptr) return false;
    if (!t.in_aura.empty() && !in_rule_aura(state, side, t.in_aura, *u)) return false;
    if (!t.up_to_units.empty() && !record_unit_matches(state, t.up_to_units.front(), side, *u)) return false;
    return true;
}

// One unit against the TARGET (its filter and conditions), 15.01's one stratagem per unit per phase and 01.07.
// M203 (D-233, ST3): `units`: an "also" part's filter in place of the main part's (nullptr: the main part's).
std::optional<std::string> target_problem(const GameState& state, Side side, const RuleRecord& r, Stratagem s,
                                          const StratagemMoment& moment, UnitId target,
                                          const RecordUnitFilter* units = nullptr) {
    const RecordTarget& t = r.stratagem->target;
    const std::string name = label_of(state, s);
    if (t.destroyer) {
        // M181b (D-199, F6): "TARGET: That enemy unit" (the one that destroyed the WHEN's unit, the window's destroyer):
        // an enemy unit, so 01.07's battle-shock is its own player's (no own stratagem targets it).
        const Unit* e = on_field(state, target);
        if (e == nullptr || e->side == side) {
            return "15.01 (D-199): " + name + " targets an enemy unit on the battlefield (" + unit_label(target) +
                   " is not)";
        }
        if (!contains(moment.hit, target)) {
            return "15.01 (D-199): " + unit_label(target) + " is not " + name +
                   "'s TARGET (it did not destroy the unit its WHEN is about)";
        }
        if (contains(state.stratagems[side_index(side)].targeted_this_phase, target)) {
            return "15.01: " + unit_label(target) + " has already been targeted by a stratagem of " + side_label(side) +
                   " this phase";
        }
        if (!record_unit_matches(state, t.units, side, *e)) {
            return "15.01 (D-151): " + unit_label(target) + " is not " + name + "'s TARGET (its keywords)";
        }
        return std::nullopt;
    }
    // M165 (D-171): or one of its units in Strategic Reserves (Seeded Broods).
    // M168 (D-174): or the destroyed unit its WHEN is about ("even though it was just destroyed").
    // M174b (D-189, TP1): or a unit embarked within a TRANSPORT on the battlefield.
    const EmbarkedUnit* aboard = t.embarked || t.embarked_in_targeted ? find_embarked(state, target) : nullptr;
    const Unit* u = t.in_reserves                            ? find_in_reserves(state, target)
                    : t.just_destroyed                       ? state.find_unit(target)
                    : t.embarked || t.embarked_in_targeted   ? (aboard != nullptr && on_field(state, aboard->transport) != nullptr
                                                                    ? &aboard->unit
                                                                    : nullptr)
                                                             : on_field(state, target);
    // A deadly_demise WHEN is about a model just destroyed (Corrosive Viscera: "that ... MONSTER model"): its unit may
    // still be on the battlefield. A destroyed WHEN's unit is the destroyed one.
    if (t.just_destroyed && u != nullptr && !is_destroyed(*u) && moment.timing != WindowTiming::BeforeDeadlyDemise) {
        u = nullptr;
    }
    if (u == nullptr || u->side != side) {
        return "15.01: " + name + " targets one of " + side_label(side) + "'s units " +
               (t.in_reserves                          ? "in Strategic Reserves"
                : t.embarked || t.embarked_in_targeted ? "embarked within a TRANSPORT on the battlefield"
                                                       : "on the battlefield") +
               " (" + unit_label(target) + " is not)";
    }
    if (contains(state.stratagems[side_index(side)].targeted_this_phase, target)) {
        return "15.01: " + unit_label(target) + " has already been targeted by a stratagem of " + side_label(side) +
               " this phase";
    }
    // M168 (D-174, Codex on PR 125): "even though it was just destroyed" waives only the destruction: 01.07 holds.
    // M203 (D-233, ST3): unless a record lets its player target it while battle-shocked.
    if (u->battle_shocked && !record_shocked_target(state, *u)) {
        return "01.07: " + unit_label(target) + " is battle-shocked, so its player can't target it with stratagems";
    }
    // M174b (D-189, ST1): "cannot be targeted by controlling player stratagems" (Coronal Susurrant), "cannot be targeted
    // with the X stratagem" (Inner Circle).
    if (const std::optional<std::uint32_t> ri = record_no_stratagems(state, *u, s)) {
        return "15.01 (D-189): " + record_name(state, *ri) + ": " + unit_label(target) + " can't be targeted with " + name;
    }
    const std::string not_target = "15.01 (D-151): " + unit_label(target) + " is not " + name + "'s TARGET";
    if (!record_unit_matches(state, units != nullptr ? *units : t.units, side, *u)) return not_target + " (its keywords)";
    if (t.trigger_unit && moment.unit != target) return not_target + " (the unit its WHEN is about)";
    if (t.targeted) {
        // M176 (D-192, F1): a has_shot WHEN's targets are the window's (the attacks are resolved); a targets_selected
        // WHEN's are the deferred shooting's selections.
        const bool shot = moment.timing == WindowTiming::AfterShooting;
        if (shot ? !contains(moment.targets, target)
                 : (!moment.unit || !contains(selected_attack_targets(state, *moment.unit), target))) {
            return not_target + " (a target of the attacking unit's attacks)";
        }
    }
    // M176 (D-192, F6): "one enemy unit that friendly unit was engaged with as it began its Fall Back move".
    if (t.fell_back_from && !contains(moment.left, target)) {
        return not_target + " (its unit was not engaged with it as it began to Fall Back)";
    }
    // M174b (D-189, TP1): "One friendly unit embarked within that TRANSPORT unit" (one the attacking unit targeted).
    // M177 (D-193, the review): a has_shot WHEN's targets are the window's, as F1's (D-192): the deferred shooting's
    // selections are gone once the attacks are resolved.
    if (t.embarked_in_targeted) {
        const bool shot = moment.timing == WindowTiming::AfterShooting;
        if (aboard == nullptr ||
            (shot ? !contains(moment.targets, aboard->transport)
                  : (!moment.unit || !contains(selected_attack_targets(state, *moment.unit), aboard->transport)))) {
            return not_target + " (embarked within a TRANSPORT the attacking unit targeted)";
        }
    }
    // M162 (D-168): "that was hit by one or more of those attacks" (the attacking unit's, its has_shot WHEN's).
    if (t.hit && !contains(moment.hit, target)) return not_target + " (it was not hit by those attacks)";
    // M174 (D-187, TG1): "that was selected as a charge target by that enemy unit this phase" (11.04: its charge move's).
    if (t.charge_target) {
        const bool charged = moment.unit && state.flow.move && state.flow.move->unit == *moment.unit &&
                             state.flow.move->type == MoveType::Charge && contains(state.flow.move->targets, target);
        if (!charged) return not_target + " (it is not a charge target of that enemy unit)";
    }
    // M168 (D-174): "that lost one or more wounds as a result of those attacks".
    if (t.wounded && !contains(moment.wounded, target)) return not_target + " (it lost no wounds to those attacks)";
    // M175 (D-191, F3): "if those attacks destroyed a model in a friendly ... unit".
    if (t.lost_models && !contains(moment.lost_models, target)) {
        return not_target + " (those attacks destroyed none of its models)";
    }
    // M162 (D-168): "that was eligible to fight this phase" (12.01's Fight phase: eligible when its steps started).
    if (t.was_eligible_to_fight && !u->phase_flags.eligible_to_fight_this_phase) {
        return not_target + " (it was not eligible to fight this phase)";
    }
    if (t.not_selected_to_shoot && u->phase_flags.selected_to_shoot) {
        return not_target + " (it has been selected to shoot this phase)";
    }
    if (t.not_selected_to_fight && u->phase_flags.selected_to_fight) {  // M168 (D-174)
        return not_target + " (it has been selected to fight this phase)";
    }
    if (t.eligible_to_fight && !eligible_to_fight(state, *u)) return not_target + " (it is not eligible to fight, 12.04)";
    // M150 (D-152): "not within Engagement Range of one or more enemy units".
    if (t.unengaged && is_engaged(state, *u)) return not_target + " (it is within Engagement Range of an enemy unit)";
    if (t.away_in > 0) {  // M161 (D-167, S3): "more than N\" away from all enemy units"
        const float range = inches_to_mm(static_cast<float>(t.away_in));
        for (const Unit& v : state.units) {
            if (v.side == side || is_destroyed(v)) continue;
            const std::optional<float> d = unit_distance(*u, v);
            if (d && !more_than(*d, range)) {
                return not_target + " (it is not more than " + std::to_string(t.away_in) + "\" from every enemy unit)";
            }
        }
    }
    if (t.near_trigger_unit > 0) {  // "within 8\" of that enemy unit"
        const Unit* other = moment.unit ? on_field(state, *moment.unit) : nullptr;
        std::optional<float> d = other != nullptr ? unit_distance(*u, *other) : std::nullopt;
        // M168 (D-174): a destroyed unit's last model as it was (05.04.06: Reclaim Biomass), or the model whose Deadly
        // Demise is about to be rolled (Detonator: "within 18\" of that enemy model when it was destroyed").
        if (moment.last_model && (other == nullptr || moment.timing == WindowTiming::BeforeDeadlyDemise)) {
            d = model_distance_to_unit(pose_of(*moment.last_model), *u);
        }
        if (!d || !within(*d, inches_to_mm(static_cast<float>(t.near_trigger_unit)))) {
            return not_target + " (it is not within " + std::to_string(t.near_trigger_unit) + "\" of " +
                   (moment.unit ? unit_label(*moment.unit) : std::string("the unit its WHEN is about")) + ")";
        }
    }
    if (!t.engaged_with.empty()) {  // "within Engagement Range of your focus of hatred"
        const std::vector<UnitId> engaged_with = engaged_enemy_units(state, *u);
        const bool engaged = std::any_of(engaged_with.begin(), engaged_with.end(),
                                         [&](UnitId e) { return in_named_selection(state, side, t.engaged_with, e); });
        if (!engaged) return not_target + " (it is not within Engagement Range of its " + t.engaged_with + ")";
    }
    // M181 (D-198, F1): a WHEN of either step: the unit about to make that step's move.
    if (t.about_to_consolidate && (!t.about_to_pile_in || moment.consolidate_step) && !eligible_to_consolidate(state, *u)) {
        return not_target + " (the unit about to Consolidate, 12.08)";
    }
    // The review of M181: and one that can pile in now (12.03's pile-in targets, as the Pile In decision's
    // StartPileIn); at an Overrun's additional pile-in (12.06), the overrunning unit.
    if (t.about_to_pile_in && (!t.about_to_consolidate || moment.pile_in_step)) {
        const bool can = moment.overrun_pile_in
                             ? *moment.overrun_pile_in == u->id && !pile_in_target_options(state, *u).empty()
                             : eligible_to_pile_in(state, *u) && !u->phase_flags.piled_in &&
                                   !pile_in_target_options(state, *u).empty();
        if (!can) {
            return not_target + (moment.overrun_pile_in ? " (the unit about to make its additional pile-in move, 12.06)"
                                                         : " (the unit about to pile in, 12.02)");
        }
    }
    // An effect's Normal move needs a unit that can make one now (09.05, app 09.05.01); M160 (D-166, M4): or its Fall
    // Back move, where the step makes one while the unit is engaged.
    for (const RecordEffect& e : r.effects) {
        if (auto p = record_move_step_problem(state, *u, e)) return not_target + " (" + *p + ")";
    }
    return std::nullopt;
}

}  // namespace

bool stratagem_targets_model(const GameState& state, Stratagem s) {
    const RuleRecord* r = faction_stratagem_record(state, s);
    return r != nullptr && r->stratagem->target.model.has_value();
}

std::vector<ModelId> stratagem_target_models(const GameState& state, Stratagem s, const Unit& unit) {
    std::vector<ModelId> out;
    const RuleRecord* r = faction_stratagem_record(state, s);
    if (r == nullptr || !r->stratagem->target.model) return out;
    for (const Model& m : unit.models) {
        if (record_model_matches(*r->stratagem->target.model, unit, m)) out.push_back(m.id);
    }
    return out;
}

namespace {

// M203 (D-233, ST3): an "also" part's counts: the fewest and the most of its units.
int also_min(const RecordTarget::Also& p) { return p.exactly > 0 ? p.exactly : p.at_least; }
int also_max(const RecordTarget::Also& p) {
    return p.exactly > 0 ? p.exactly : p.up_to > 0 ? p.up_to : std::numeric_limits<int>::max();
}

// M203 (D-233, ST3): `other` as one of an "also" part's units beside the main part's unit `main`: the part's filter and
// the TARGET's conditions (target_problem), within N" of and visible to the main part's unit, engaged with an enemy unit
// it is engaged with too.
std::optional<std::string> also_problem(const GameState& state, Side side, const RuleRecord& r, Stratagem s,
                                        const StratagemMoment& moment, const RecordTarget::Also& p, UnitId main,
                                        UnitId other) {
    if (other == main) return "15.01 (D-233): " + unit_label(other) + " is listed twice";
    if (auto q = target_problem(state, side, r, s, moment, other, &p.units)) return q;
    const Unit* m = on_field(state, main);
    const Unit* o = on_field(state, other);
    const std::string name = label_of(state, s);
    if (m == nullptr || o == nullptr) {
        return "15.01 (D-233): " + name + "'s units are on the battlefield (" + unit_label(other) + " is not)";
    }
    if (p.within_in > 0) {
        const float range = inches_to_mm(static_cast<float>(p.within_in));
        const bool near = std::any_of(m->models.begin(), m->models.end(), [&](const Model& x) {
            const std::optional<float> d = model_distance_to_unit(pose_of(x), *o);
            return d && within(*d, range);
        });
        if (!near) {
            return "15.01 (D-233): " + unit_label(other) + " is not within " + std::to_string(p.within_in) + "\" of " +
                   unit_label(main) + " (" + name + ")";
        }
    }
    if (p.visible && std::none_of(m->models.begin(), m->models.end(),
                                  [&](const Model& x) { return unit_visible_to_model(state, x, *o); })) {
        return "15.01 (D-233): " + unit_label(other) + " is not visible to " + unit_label(main) + " (" + name + ")";
    }
    if (p.engaged_with_same) {
        const std::vector<UnitId> mine = engaged_enemy_units(state, *m);
        const std::vector<UnitId> theirs = engaged_enemy_units(state, *o);
        if (std::none_of(mine.begin(), mine.end(), [&](UnitId e) { return contains(theirs, e); })) {
            return "15.01 (D-233): " + unit_label(other) + " is not engaged with an enemy unit " + unit_label(main) +
                   " is engaged with (" + name + ")";
        }
    }
    return std::nullopt;
}

// M203 (D-233, ST3): the further targets (after the main part's unit, `targets[0]`) listed part by part in the order of
// the parts: each part takes the units that follow, as many as it can (at most its most), and needs its fewest.
std::optional<std::string> also_targets_problem(const GameState& state, Side side, const RuleRecord& r, Stratagem s,
                                                const StratagemMoment& moment, const std::vector<UnitId>& targets) {
    const std::string name = label_of(state, s);
    std::size_t next = 1;
    for (const RecordTarget::Also& p : r.stratagem->target.also) {
        int taken = 0;
        while (next < targets.size() && taken < also_max(p) &&
               !also_problem(state, side, r, s, moment, p, targets[0], targets[next])) {
            ++taken;
            ++next;
        }
        if (taken < also_min(p)) {
            if (next < targets.size()) {
                if (auto q = also_problem(state, side, r, s, moment, p, targets[0], targets[next])) return q;
            }
            return "15.01 (D-233): " + name + " targets " + std::to_string(also_min(p)) + " or more units of a part " +
                   "beside " + unit_label(targets[0]) + " (" + std::to_string(taken) + " listed)";
        }
    }
    if (next < targets.size()) {
        return "15.01 (D-233): " + unit_label(targets[next]) + " is not one of " + name + "'s further targets";
    }
    return std::nullopt;
}

// M203 (D-233, ST3): the sets of further targets offered (each part's units in unit order: its fewest, or every count up
// to its most where that is small; own decision: at most kAlsoSets sets).
constexpr std::size_t kAlsoSets = 64;
void add_also_sets(const GameState& state, Side side, const RuleRecord& r, Stratagem s, const StratagemMoment& moment,
                   std::size_t part, std::vector<UnitId>& set, std::vector<std::vector<UnitId>>& out) {
    if (out.size() >= kAlsoSets) return;
    const std::vector<RecordTarget::Also>& parts = r.stratagem->target.also;
    if (part == parts.size()) {
        // Only a set the greedy reading accepts (a unit of two parts' filters can fall to the earlier part).
        if (!also_targets_problem(state, side, r, s, moment, set)) out.push_back(set);
        return;
    }
    const RecordTarget::Also& p = parts[part];
    // M207 (D-237, own decision): a part of the main part's own units, in no relation to its unit ("Any number of ...
    // units": FLEXIBLE COMMAND), lists each set once, its main part's unit the first in unit order.
    const bool alike = p.units == r.stratagem->target.units && p.within_in == 0 && !p.visible && !p.engaged_with_same;
    std::vector<UnitId> cands;
    for (const Unit& u : state.units) {
        if (alike && u.id.v < set.front().v) continue;
        if (u.side == side && !contains(set, u.id) && !also_problem(state, side, r, s, moment, p, set.front(), u.id)) {
            cands.push_back(u.id);
        }
    }
    const int lo = also_min(p);
    const int hi = std::min<int>(p.at_least > 0 ? lo : also_max(p), static_cast<int>(cands.size()));
    // Each subset of `cands` of a size from lo to hi, in unit order.
    const auto grow = [&](auto& self, std::size_t from, int size) -> void {
        if (out.size() >= kAlsoSets) return;
        if (size >= lo) add_also_sets(state, side, r, s, moment, part + 1, set, out);
        if (size == hi) return;
        for (std::size_t k = from; k < cands.size(); ++k) {
            set.push_back(cands[k]);
            self(self, k + 1, size + 1);
            set.pop_back();
        }
    };
    grow(grow, 0, 0);
}

}  // namespace

std::optional<std::string> faction_stratagem_problem(const GameState& state, Side side, Stratagem s,
                                                     const StratagemMoment& moment, const std::vector<UnitId>& targets,
                                                     std::optional<RuleBlockRef> discount) {
    if (auto p = faction_when_problem(state, side, s, moment)) return p;
    const RuleRecord& r = *faction_stratagem_record(state, s);
    const std::string name = label_of(state, s);
    const std::size_t i = side_index(side);
    if (targets.empty()) return "15.01: select the unit(s) " + name + " targets";
    // M161 (D-167, S1): the opponent's increases first, then the use's own change (15.01.01). M167 (D-173): the stated
    // cost multiplied first (Striding Colossus).
    const int own = stated_cost(state, side, r.stratagem->cp, targets);
    const int base = own + stratagem_increase(state, side, targets);
    if (discount) {
        if (auto p = discount_problem(state, side, base, targets, *discount, s)) return p;
    }
    const int cost = capped_stratagem_cost(own, discounted_cost(state, base, discount));
    if (state.command_points[i] < cost) {
        return "15.01: " + side_label(side) + " has " + std::to_string(state.command_points[i]) + " CP; " + name +
               " costs " + std::to_string(cost) + "CP";
    }
    if (contains(state.stratagems[i].used_this_phase, s)) {
        return "15.01: " + side_label(side) + " has already used " + name + " this phase";
    }
    if (r.stratagem->once_per_battle && contains(state.stratagems[i].used_this_battle, s)) {  // M168b (D-175)
        return "15.01 (D-175): " + name + " can be used only once per battle, and " + side_label(side) + " has used it";
    }
    for (std::size_t k = 0; k < targets.size(); ++k) {
        if (std::find(targets.begin(), targets.begin() + static_cast<std::ptrdiff_t>(k), targets[k]) !=
            targets.begin() + static_cast<std::ptrdiff_t>(k)) {
            return "15.01: " + unit_label(targets[k]) + " is listed twice";
        }
        if (k > 0 && !r.stratagem->target.also.empty()) continue;  // M203 (D-233): the "also" parts' own checks
        if (auto p = target_problem(state, side, r, s, moment, targets[k])) return p;
        // M168 (D-174, Codex on PR 125): a TARGET model of the unit.
        if (r.stratagem->target.model) {
            const Unit* u = state.find_unit(targets[k]);
            if (u == nullptr || stratagem_target_models(state, s, *u).empty()) {
                return "15.01 (D-174): " + unit_label(targets[k]) + " has no model " + name + " can target";
            }
        }
    }
    const RecordTarget& t = r.stratagem->target;
    if (!t.also.empty()) return also_targets_problem(state, side, r, s, moment, targets);  // M203 (D-233, ST3)
    if (targets.size() > 1) {
        if (static_cast<int>(targets.size()) > t.up_to) {
            return "15.01 (D-151): " + name + " targets " + (t.up_to > 1 ? "up to " + std::to_string(t.up_to) + " units"
                                                                         : std::string("one unit"));
        }
        for (const UnitId u : targets) {
            // M163 (D-169): without an aura, any N of them (Siegebreaker Strike's "up to two ... units").
            if (!t.in_aura.empty() && !several_ok(state, side, t, u)) {
                return "15.01 (D-151): " + name + " targets up to " + std::to_string(t.up_to) + " units within " +
                       t.in_aura + " range, or one other (" + unit_label(u) + " is not within it)";
            }
            // M165 (D-171): up to N of a filter, or one other.
            if (!t.up_to_units.empty() && !several_ok(state, side, t, u)) {
                return "15.01 (D-171): " + name + " targets up to " + std::to_string(t.up_to) + " units of its kind, or "
                       "one other (" + unit_label(u) + " is not of that kind)";
            }
        }
    }
    return std::nullopt;
}

std::vector<std::vector<UnitId>> faction_target_sets(const GameState& state, Side side, Stratagem s,
                                                     const StratagemMoment& moment) {
    std::vector<std::vector<UnitId>> out;
    if (faction_when_problem(state, side, s, moment)) return out;
    const RuleRecord& r = *faction_stratagem_record(state, s);
    std::vector<UnitId> single;
    const RecordTarget& t = r.stratagem->target;
    if (t.destroyer) {  // M181b (D-199, F6): the enemy unit that destroyed the WHEN's unit
        for (const UnitId u : moment.hit) {
            if (!target_problem(state, side, r, s, moment, u)) single.push_back(u);
        }
    } else if (t.embarked || t.embarked_in_targeted) {  // M174b (D-189, TP1): a unit embarked within a TRANSPORT
        for (const EmbarkedUnit& e : state.embarked) {
            if (e.unit.side == side && !target_problem(state, side, r, s, moment, e.unit.id)) single.push_back(e.unit.id);
        }
    } else {
        for (const Unit& u : t.in_reserves ? state.reserves : state.units) {  // M165 (D-171): or in Strategic Reserves
            if (u.side == side && !target_problem(state, side, r, s, moment, u.id)) single.push_back(u.id);
        }
    }
    if (!t.also.empty()) {  // M203 (D-233, ST3): the main part's unit and its further targets
        for (const UnitId u : single) {
            std::vector<UnitId> set{u};
            std::vector<std::vector<UnitId>> sets;
            add_also_sets(state, side, r, s, moment, 0, set, sets);
            out.insert(out.end(), sets.begin(), sets.end());
        }
        return out;
    }
    for (const UnitId u : single) out.push_back({u});
    if (t.up_to < 2) return out;
    std::vector<UnitId> near;
    for (const UnitId u : single) {
        if (!several_ok(state, side, t, u)) continue;
        near.push_back(u);
    }
    // Own decision (D-151): every set of 2..N units in the aura, in unit order (N is 2 in the stock records).
    std::vector<std::vector<UnitId>> grow;
    for (std::size_t a = 0; a < near.size(); ++a) grow.push_back({near[a]});
    for (int size = 2; size <= t.up_to; ++size) {
        std::vector<std::vector<UnitId>> next;
        for (const std::vector<UnitId>& g : grow) {
            const auto last = std::find(near.begin(), near.end(), g.back());
            for (auto it = last + 1; it != near.end(); ++it) {
                std::vector<UnitId> x = g;
                x.push_back(*it);
                next.push_back(x);
            }
        }
        for (const std::vector<UnitId>& x : next) out.push_back(x);
        grow = std::move(next);
    }
    return out;
}

bool can_use_faction_stratagem(const GameState& state, Side side, const StratagemMoment& moment) {
    if (!records_in_play(state)) return false;
    const int reach = state.command_points[side_index(side)] + best_discount(state, side);
    for (const Stratagem s : faction_stratagems(state, side)) {
        if (faction_when_problem(state, side, s, moment)) continue;
        if (contains(state.stratagems[side_index(side)].used_this_phase, s)) continue;
        const int base = stratagem_base_cost(state, s, std::nullopt);
        if (reach < base) continue;
        for (const std::vector<UnitId>& t : faction_target_sets(state, side, s, moment)) {
            if (!faction_stratagem_problem(state, side, s, moment, t, std::nullopt)) return true;
            for (const RuleBlockRef& d : stratagem_discounts(state, side, base, t, s)) {  // M177 (D-193, F2)
                if (!faction_stratagem_problem(state, side, s, moment, t, d)) return true;
            }
        }
    }
    return false;
}

std::vector<RuleBlockRef> stratagem_discounts(const GameState& state, Side side, int base,
                                              const std::vector<UnitId>& targets, std::optional<Stratagem> s) {
    std::vector<RuleBlockRef> out;
    // Own decision (D-151): no change offered to a 0CP use, but D-167's "regardless" (discount_problem).
    if (!records_in_play(state)) return out;
    const ArmyRulesState& ar = *state.army_rules;
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        const std::vector<RecordEffect>& effects = ar.records[ri].effects;
        for (std::uint32_t ei = 0; ei < effects.size(); ++ei) {
            if (!effects[ei].stratagem_cost) continue;
            const RuleBlockRef ref{ri, ei, 0};
            if (!discount_problem(state, side, base, targets, ref, s)) out.push_back(ref);
        }
    }
    return out;
}

std::optional<std::string> discount_problem(const GameState& state, Side side, int base,
                                            const std::vector<UnitId>& targets, const RuleBlockRef& d,
                                            std::optional<Stratagem> s) {
    if (!records_in_play(state) || d.record >= state.army_rules->records.size() ||
        d.effect >= state.army_rules->records[d.record].effects.size() ||
        !state.army_rules->records[d.record].effects[d.effect].stratagem_cost || d.block != 0) {
        return std::string("15.01.01 (D-151): no such rule changes a stratagem's cost");
    }
    const ArmyRulesState& ar = *state.army_rules;
    const RecordEffect& e = ar.records[d.record].effects[d.effect];
    const std::string name = record_name(state, d.record);
    if (!attached_to(ar, d.record, side)) return "15.01.01 (D-151): " + name + " is not " + side_label(side) + "'s rule";
    if (e.cost_opponent) return "15.01.01 (D-167): " + name + " increases the opponent's cost, as it applies";
    // M161 (D-167, S2): a change for some core stratagems only; "regardless" is offered at 0CP too.
    // M177 (D-193, F2): or for some faction stratagems, by their records' Wahapedia ids.
    if (!e.cost_stratagems.empty() || !e.cost_wahapedia.empty()) {
        const std::optional<std::uint32_t> faction = s ? stratagem_record(*s) : std::nullopt;
        const bool named = s && (faction ? *faction < ar.records.size() && contains(e.cost_wahapedia, ar.records[*faction].key.id)
                                         : contains(e.cost_stratagems, *s));
        if (!named) return "15.01.01 (D-167): " + name + " changes the cost of other stratagems";
    }
    if (base <= 0 && !e.cost_regardless) return "15.01.01: the stratagem costs 0CP already (never below 0)";
    if (cost_rule_spent(state, d, side, targets)) {
        return "15.01.01 (D-151): " + name + " can be used " + std::string(limit_words(e.limit)) + " (app 01.03.01), and " +
               side_label(side) + " has used it";
    }
    const bool reaches = std::any_of(targets.begin(), targets.end(), [&](UnitId id) {
        const Unit* u = on_field(state, id);
        if (u == nullptr) u = find_in_reserves(state, id);  // Codex on PR 122 (D-171): Rapid Ingress's target
        return u != nullptr && cost_rule_reaches(state, ar, d.record, e, side, *u);
    });
    if (!reaches) return "15.01.01 (D-151): " + name + " changes the cost of a stratagem that targets its unit (or a "
                         "unit within its range)";
    // M174 (D-187, TK1): "you can use that token" (Teleport Homer): the target's own marker of that name on the
    // battlefield, and a set-up within its range of it (as D-112 offers Rapid Ingress only when a set-up exists).
    if (!e.cost_marker.empty()) {
        const UnitId target = targets.front();
        const bool token = std::any_of(state.markers.begin(), state.markers.end(), [&](const RuleMarker& m) {
            return m.name == e.cost_marker && m.side == side && m.unit == target;
        });
        if (!token) return "15.01.01 (D-187): " + name + " needs " + unit_label(target) + "'s " + e.cost_marker;
        GameState trial = state;
        trial.flow.ingress = target;
        trial.flow.ingress_marker = d;
        if (!propose_set_up(trial, target)) {
            return "15.07 (D-187): " + unit_label(target) + " can't be set up within " +
                   std::to_string(e.cost_marker_in) + "\" of its " + e.cost_marker;
        }
    }
    return std::nullopt;
}

int discounted_cost(const GameState& state, int base, std::optional<RuleBlockRef> discount) {
    if (!discount || !state.army_rules || discount->record >= state.army_rules->records.size()) return base;
    const std::vector<RecordEffect>& effects = state.army_rules->records[discount->record].effects;
    if (discount->effect >= effects.size() || !effects[discount->effect].stratagem_cost) return base;
    if (effects[discount->effect].cost_free) return 0;  // M161 (D-167, S2): "for 0CP"
    return std::max(0, base + *effects[discount->effect].stratagem_cost);  // 15.01.01: never below 0CP
}

bool discount_regardless(const GameState& state, std::optional<RuleBlockRef> discount) {
    if (!discount || !state.army_rules || discount->record >= state.army_rules->records.size()) return false;
    const std::vector<RecordEffect>& effects = state.army_rules->records[discount->record].effects;
    return discount->effect < effects.size() && effects[discount->effect].cost_regardless;
}

bool discount_uses_token(const GameState& state, std::optional<RuleBlockRef> discount) {
    if (!discount || !state.army_rules || discount->record >= state.army_rules->records.size()) return false;
    const std::vector<RecordEffect>& effects = state.army_rules->records[discount->record].effects;
    return discount->effect < effects.size() && !effects[discount->effect].cost_marker.empty();
}

int stratagem_use_total(const GameState& state, Side side, Stratagem s, std::optional<StratagemMode> mode,
                        const std::vector<UnitId>& targets, std::optional<RuleBlockRef> discount) {
    const int own = stated_cost(state, side, stratagem_base_cost(state, s, mode), targets);
    return capped_stratagem_cost(own, discounted_cost(state, own + stratagem_increase(state, side, targets), discount));
}

std::vector<RuleBlockRef> stratagem_increases(const GameState& state, Side side, const std::vector<UnitId>& targets) {
    std::vector<RuleBlockRef> out;
    if (!records_in_play(state)) return out;
    const ArmyRulesState& ar = *state.army_rules;
    const Side rule_side = opponent(side);
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        const std::vector<RecordEffect>& effects = ar.records[ri].effects;
        for (std::uint32_t ei = 0; ei < effects.size(); ++ei) {
            const RecordEffect& e = effects[ei];
            const RuleBlockRef ref{ri, ei, 0};
            if (!e.cost_opponent || !attached_to(ar, ri, rule_side) || cost_rule_spent(state, ref, rule_side)) continue;
            const bool reaches = std::any_of(targets.begin(), targets.end(), [&](UnitId id) {
                const Unit* u = on_field(state, id);
                return u != nullptr && cost_rule_reaches(state, ar, ri, e, rule_side, *u);
            });
            if (reaches) out.push_back(ref);
        }
    }
    return out;
}

int capped_stratagem_cost(int own, int cost) { return std::min(cost, own + 1); }

int stated_cost_multiplier(const GameState& state, Side side, const std::vector<UnitId>& targets) {
    if (!records_in_play(state)) return 1;
    const ArmyRulesState& ar = *state.army_rules;
    int k = 1;
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        const std::vector<RecordEffect>& effects = ar.records[ri].effects;
        for (const RecordEffect& e : effects) {
            if (e.cost_multiply <= k || !attached_to(ar, ri, side)) continue;
            const bool reaches = std::any_of(targets.begin(), targets.end(), [&](UnitId id) {
                const Unit* u = on_field(state, id);
                if (u == nullptr) u = find_in_reserves(state, id);
                return u != nullptr && cost_rule_reaches(state, ar, ri, e, side, *u);
            });
            if (reaches) k = e.cost_multiply;
        }
    }
    return k;
}

int stated_cost(const GameState& state, Side side, int stated, const std::vector<UnitId>& targets) {
    return stated * stated_cost_multiplier(state, side, targets);
}

int stratagem_increase(const GameState& state, Side side, const std::vector<UnitId>& targets) {
    int n = 0;
    for (const RuleBlockRef& r : stratagem_increases(state, side, targets)) {
        n += *state.army_rules->records[r.record].effects[r.effect].stratagem_cost;
    }
    return n;
}

namespace {

// 15.02-15.12: a core stratagem's phase and whose turn it is used in.
bool core_when_in(Stratagem s, Stage stage, Side side, Side turn) {
    const auto when = [&](RecordPhase phase, RecordPlayer player) {
        return phase_is(phase, stage) && player_is(player, side, turn);
    };
    switch (s) {
        case Stratagem::CommandReroll: return true;
        case Stratagem::InsaneBravery: return when(RecordPhase::Command, RecordPlayer::Self);
        case Stratagem::Explosives: return when(RecordPhase::Shooting, RecordPlayer::Self);
        case Stratagem::CrushingImpact: return when(RecordPhase::Charge, RecordPlayer::Self);
        case Stratagem::RapidIngress:
        case Stratagem::FireOverwatch: return when(RecordPhase::Movement, RecordPlayer::Opponent);
        case Stratagem::Smokescreen: return when(RecordPhase::Shooting, RecordPlayer::Opponent);
        case Stratagem::HeroicIntervention: return when(RecordPhase::Charge, RecordPlayer::Opponent);
        case Stratagem::EpicChallenge:
        case Stratagem::Counteroffensive: return when(RecordPhase::Fight, RecordPlayer::Any);
        default: return false;
    }
}

// Whether a WHEN's trigger can come in `stage`'s phase: some name their phase themselves, with no "phase" in the record.
bool trigger_comes_in(RecordTrigger t, Stage stage) {
    switch (t) {
        case RecordTrigger::CommandPhase: return phase_is(RecordPhase::Command, stage);  // 08.04
        case RecordTrigger::SelectedToMove:                                              // 09.02
        case RecordTrigger::EndsMove:
        case RecordTrigger::ReinforcementsStep: return phase_is(RecordPhase::Movement, stage);
        case RecordTrigger::DeclaresCharge:  // 11.02, 11.04
        case RecordTrigger::SelectsChargeTargets:
        case RecordTrigger::EndsChargeMove: return phase_is(RecordPhase::Charge, stage);
        default: return true;
    }
}

// The last step of the current phase a WHEN's moment can come in; past it, only a later phase has it.
bool moment_gone(const GameState& state, Stratagem s, const RecordOn* o) {
    const Stage now = state.flow.stage;
    const auto only = [&](RecordTrigger t) {
        return o != nullptr && !o->on.empty() && std::all_of(o->on.begin(), o->on.end(), [t](RecordTrigger x) { return x == t; });
    };
    if (s == Stratagem::Smokescreen || only(RecordTrigger::StartOfPhase)) {
        return now != Stage::StartOfCommandPhase && now != Stage::StartOfMovementPhase &&
               now != Stage::StartOfShootingPhase && now != Stage::StartOfChargePhase && now != Stage::StartOfFightPhase;
    }
    // 15.04 and 08.04: before the End of Command Phase step.
    if (s == Stratagem::InsaneBravery) return now > Stage::BattleShock;
    if (only(RecordTrigger::ReinforcementsStep)) return now > Stage::MoveUnits;  // the start of Move Units
    return only(RecordTrigger::CommandPhase) && now > Stage::CommandAbilities;
}

// 15.01.01 (D-167, D-197): an unspent change of the side's lets it use `s` regardless of its other uses this phase (Cherub).
bool again_this_phase(const GameState& state, Side side, Stratagem s) {
    if (!records_in_play(state)) return false;
    const ArmyRulesState& ar = *state.army_rules;
    const std::optional<std::uint32_t> faction = stratagem_record(s);
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        const std::vector<RecordEffect>& effects = ar.records[ri].effects;
        for (std::uint32_t ei = 0; ei < effects.size(); ++ei) {
            const RecordEffect& e = effects[ei];
            if (!e.stratagem_cost || !e.cost_regardless || e.cost_opponent || !attached_to(ar, ri, side)) continue;
            const bool any = e.cost_stratagems.empty() && e.cost_wahapedia.empty();
            const bool named = faction ? *faction < ar.records.size() && contains(e.cost_wahapedia, ar.records[*faction].key.id)
                                       : contains(e.cost_stratagems, s);
            if ((!any && !named) || cost_rule_spent(state, RuleBlockRef{ri, ei, 0}, side)) continue;
            // A unit it could target: one the rule reaches, not already targeted this phase (15.01).
            const std::vector<UnitId>& targeted = state.stratagems[side_index(side)].targeted_this_phase;
            if (std::any_of(state.units.begin(), state.units.end(), [&](const Unit& u) {
                    return u.side == side && !is_destroyed(u) && !contains(targeted, u.id) &&
                           cost_rule_reaches(state, ar, ri, e, side, u);
                })) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace

bool stratagem_still_to_come(const GameState& state, Side side, Stratagem s) {
    const Stage now = state.flow.stage;
    // The steps from the start of the battle round to the end of the Fight phase, in order of play.
    if (state.result || now < Stage::StartOfBattleRound || now > Stage::EndOfFightPhase) return false;
    const RecordOn* o = nullptr;
    if (!is_core_stratagem(s)) {
        const RuleRecord* r = faction_stratagem_record(state, s);
        if (r == nullptr || !r->stratagem) return false;
        o = &r->stratagem->when;
        if ((o->from_round != 0 && state.flow.battle_round < o->from_round) ||
            (o->to_round != 0 && state.flow.battle_round > o->to_round)) {
            return false;
        }
        const bool at_start = std::all_of(o->on.begin(), o->on.end(), [](RecordTrigger t) {
            return t == RecordTrigger::StartOfTurn || t == RecordTrigger::StartOfBattleRound;
        });
        if (at_start && now > Stage::StartOfTurn) return false;
    }
    const StratagemRecord& used = state.stratagems[side_index(side)];
    if (contains(used.used_this_battle, s)) return false;
    const Side turn = turn_of(state);
    for (const Stage stage : {Stage::StartOfCommandPhase, Stage::StartOfMovementPhase, Stage::StartOfShootingPhase,
                              Stage::StartOfChargePhase, Stage::StartOfFightPhase}) {
        const Phase phase = phase_of(stage);
        if (phase < phase_of(now)) continue;
        if (phase == phase_of(now) &&
            ((contains(used.used_this_phase, s) && !again_this_phase(state, side, s)) || moment_gone(state, s, o))) {
            continue;
        }
        if (o == nullptr) {
            if (core_when_in(s, stage, side, turn)) return true;
            continue;
        }
        const bool comes = std::any_of(o->on.begin(), o->on.end(),
                                       [stage](RecordTrigger t) { return trigger_comes_in(t, stage); });
        if (comes && phase_and_player_match(*o, stage, side, turn)) return true;
    }
    return false;
}

int best_discount(const GameState& state, Side side) {
    if (!records_in_play(state)) return 0;
    const ArmyRulesState& ar = *state.army_rules;
    int best = 0;
    for (std::uint32_t ri = 0; ri < ar.records.size(); ++ri) {
        const std::vector<RecordEffect>& effects = ar.records[ri].effects;
        for (std::uint32_t ei = 0; ei < effects.size(); ++ei) {
            const std::optional<int>& c = effects[ei].stratagem_cost;
            const bool free = effects[ei].cost_free;  // M161 (D-167, S2): any cost (a bound only)
            if (!c || (*c >= 0 && !free) || !attached_to(ar, ri, side) ||
                cost_rule_spent(state, RuleBlockRef{ri, ei, 0}, side)) {
                continue;
            }
            best = std::max(best, free ? 1000 : -*c);
        }
    }
    return best;
}

std::vector<UnitId> selected_attack_targets(const GameState& state, UnitId attacker) {
    std::vector<UnitId> out;
    const std::optional<DeferredShooting>& d = state.flow.deferred_shooting;
    if (!d || d->unit != attacker) return out;
    for (const WeaponSelection& w : d->selections) {
        if (!w.no_target && !contains(out, w.target)) out.push_back(w.target);
    }
    return out;
}

}  // namespace wh40k::core
