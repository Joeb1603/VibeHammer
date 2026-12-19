// 08 Command phase (08.02 Gain Core CP, 08.03 Battle-shock) and the End of Turn step's Regaining
// Coherency (03.03).

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

#include "core/engine/engine.hpp"
#include "core/engine/internal.hpp"
#include "core/state/transports.hpp"
#include "core/model/keywords.hpp"
#include "core/rules/leadership.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/unit_strength.hpp"
#include "core/state/queries.hpp"

namespace wh40k::core::detail {

namespace {

// 03.03 Regaining Coherency: the first unit on the battlefield that is not in coherency, the turn
// player's units first, then the opponent's, each in unit order (the order cannot change the outcome).
const Unit* first_incoherent_unit(const GameState& state) {
    const Side turn = turn_side(state);
    for (const Side side : {turn, opponent(turn)}) {
        for (const Unit& u : state.units) {
            if (u.side == side && !is_destroyed(u) && !unit_coherency(u).ok()) return &u;
        }
    }
    return nullptr;
}

}  // namespace

void gain_core_cp(GameState& state, Events& events) {
    for (const Side side : {Side::A, Side::B}) {
        int& cp = state.command_points[side_index(side)];
        cp += 1;  // 08.02: both players gain 1 CP
        events.push_back(event::CommandPointGained{side, cp});
    }
}

void battle_shock_step(GameState& state) {
    const Side active = turn_side(state);  // 01.03: no unit is selected in the Command phase
    // M111 (D-113): app 01.02.04: "The controlling player must make battle-shock rolls for units that are not on the
    // battlefield in their Command phase if they are battle-shocked, or if they are at or below half-strength": the
    // units embarked within a TRANSPORT too, in unit order with the others.
    // M114 (D-116): and the units in strategic reserves (a repositioned AIRCRAFT unit can be battle-shocked or below
    // half-strength; a unit that never arrived can be neither, so nothing changes for it).
    std::vector<const Unit*> units;
    for (const Unit& u : state.units) units.push_back(&u);
    for (const EmbarkedUnit& e : state.embarked) units.push_back(&e.unit);
    for (const Unit& u : state.reserves) units.push_back(&u);
    std::stable_sort(units.begin(), units.end(), [](const Unit* a, const Unit* b) { return a->id < b->id; });
    for (const Unit* unit : units) {
        const Unit& u = *unit;
        if (u.side != active || is_destroyed(u)) continue;
        // 08.03: units that are battle-shocked, or at or below half-strength (Appendix). D-095 (M94): each one's roll
        // waits for the active player, in unit order (a roll changes nothing but its own unit, so the units are those
        // the step started with).
        // M159 (D-165, T8): or below Starting Strength, where a record's battle_shock_step block has it take one.
        if (!u.battle_shocked && !at_or_below_half_strength(u)) {
            if (!records_in_play(state)) continue;
            const BattleShockStepRule r = battle_shock_step_rule(state, u);
            // M168b (D-175): a Starting Strength of 1 counts as below it while wounded, where the block says so.
            const bool wounded_single = r.wounded_single && u.starting_strength == 1 &&
                                        std::any_of(u.models.begin(), u.models.end(), [](const Model& m) {
                                            return m.wounds_remaining < m.characteristics.wounds;
                                        });
            if (!r.holds || (!below_starting_strength(u) && !wounded_single)) continue;
        }
        state.flow.battle_shock_tests.push_back(u.id);
        if (records_in_play(state) && battle_shock_step_rule(state, u).no_other_tests) {
            find_any_unit(state, u.id)->phase_flags.no_other_battle_shock_tests = true;
        }
    }
    offer_battle_shock_window(state);  // D-096: 15.04, just before the first roll
}

namespace {

// 01.07 / 08.03: a battle-shock roll's consequence, once it stands (M147: after a record's re-roll).
void settle_battle_shock_roll(GameState& state, Unit& u, const BattleShockRoll& roll, Events& events) {
    const bool was_shocked = u.battle_shocked;
    apply_battle_shock_roll(u, roll);
    action_after_battle_shock(state, u, events);  // M108 (D-110): 01.07, FAQ Q16
    if (was_shocked && roll.leadership.success) {
        u.battle_shocked = false;  // 08.03: it is no longer battle-shocked
        events.push_back(event::BattleShockEnded{u.id});
    }
    test_taken(state, u.id, true, roll.leadership.success, events);  // M159 (D-165, T10)
    offer_battle_shock_window(state);  // D-096: 15.04, just before the next unit's roll
}

}  // namespace

void make_owed_battle_shock_roll(GameState& state, DiceSource& dice, Events& events) {
    std::vector<UnitId>& owed = state.flow.battle_shock_tests;
    if (owed.empty()) throw std::logic_error("D-095: no battle-shock roll is owed");
    Unit& u = *find_any_unit(state, owed.front());  // M111 (D-113): an embarked unit too
    owed.erase(owed.begin());
    const BattleShockRoll roll = make_battle_shock_roll(dice, state, u);  // one roll per unit (D-015)
    events.push_back(event::BattleShockRolled{u.id, roll});
    if (records_in_play(state)) {
        // M147 (D-149): a record can re-roll it (15.02 doesn't): the roll waits in its window like any other.
        std::vector<int> faces{roll.leadership.roll.dice[0], roll.leadership.roll.dice[1]};
        if (roll.leadership.third_die) faces.push_back(*roll.leadership.third_die);
        after_roll(state, RollKind::BattleShock, u.id, 0, std::move(faces), {}, events);
        return;
    }
    settle_battle_shock_roll(state, u, roll, events);
}

void apply_battle_shock_faces(GameState& state, UnitId unit, const std::vector<int>& faces, Events& events) {
    Unit& u = *find_any_unit(state, unit);
    settle_battle_shock_roll(state, u, battle_shock_roll_from_faces(state, u, faces), events);
}

event::BattleShockRolled battle_shock_roll_result(const GameState& state, UnitId unit, const std::vector<int>& faces) {
    return event::BattleShockRolled{unit, battle_shock_roll_from_faces(state, *find_unit_anywhere(state, unit), faces)};
}

// D-096: 15.04 Insane Bravery: the front test's battle-shock roll is automatically successful (01.05.01): no dice are
// rolled. The unit isn't battle-shocked (01.07 bars the stratagem otherwise), so nothing else changes.
void pass_battle_shock_automatically(GameState& state, UnitId unit, Events& events) {
    std::vector<UnitId>& owed = state.flow.battle_shock_tests;
    if (owed.empty() || owed.front() != unit) throw std::logic_error("D-096: no battle-shock roll is owed by that unit");
    owed.erase(owed.begin());
    events.push_back(event::BattleShockPassedAutomatically{unit});
}

std::optional<PendingDecision> battle_shock_decision(const GameState& state) {
    if (state.flow.battle_shock_tests.empty()) return std::nullopt;
    const Unit& u = *find_unit_anywhere(state, state.flow.battle_shock_tests.front());  // M111 (D-113)
    return PendingDecision{u.side, decision::RollDice{RollKind::BattleShock, u.id}};  // 01.07: its player rolls
}

std::optional<PendingDecision> coherency_decision(const GameState& state) {
    if (const Unit* u = first_incoherent_unit(state)) {
        return PendingDecision{u->side, decision::RestoreCoherency{u->id}};  // its controlling player
    }
    return std::nullopt;
}

std::vector<GameAction> legal_for(const GameState& state, const decision::RestoreCoherency& d) {
    std::vector<GameAction> out;
    for (const Model& m : state.find_unit(d.unit)->models) {
        out.push_back(action::RemoveModelForCoherency{d.unit, m.id});
    }
    return out;
}

ValidationResult validate_details(const GameState& state, Side, const action::RemoveModelForCoherency& a) {
    const auto& d = std::get<decision::RestoreCoherency>(state.pending->kind);
    if (a.unit != d.unit) {
        return ValidationResult::failure("03.03: models are being removed from " + unit_label(d.unit) + ", not " +
                                         unit_label(a.unit));
    }
    if (find_model(*state.find_unit(a.unit), a.model) == nullptr) {
        return ValidationResult::failure("03.03: model " + std::to_string(a.model.v) + " is not in " +
                                         unit_label(a.unit));
    }
    return ValidationResult::success();
}

void apply_details(GameState& state, Side, const action::RemoveModelForCoherency& a, DiceSource&, Events& events) {
    // 03.03: removed models are destroyed, but they do not trigger rules that apply when a model is
    // destroyed. A unit of one model is always in coherency, so the unit is never emptied.
    Unit& u = *state.find_unit(a.unit);
    record_model_destroyed(state, u, a.model);  // M119 (D-121): "removed models are destroyed"
    u.models.erase(std::find_if(u.models.begin(), u.models.end(), [&](const Model& m) { return m.id == a.model; }));
    events.push_back(event::ModelRemovedForCoherency{a.unit, a.model});
}

}  // namespace wh40k::core::detail
