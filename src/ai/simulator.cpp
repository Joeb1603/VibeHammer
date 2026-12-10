#include "simulator.hpp"

#include <exception>
#include <string>
#include <utility>

#include "core/engine/engine.hpp"
#include "core/rules/flying.hpp"

namespace wh40k::ai {

Simulator::Simulator(core::GameState state, std::uint64_t dice_seed)
    : state_(std::move(state)), dice_{dice_seed, 0} {}

void Simulator::reset(const core::GameState& state, std::uint64_t dice_seed) {
    state_ = state;
    dice_ = core::DiceState{dice_seed, 0};
    steps_ = 0;
}

core::ValidationResult Simulator::step(core::Side side, const core::GameAction& action,
                                       std::vector<core::GameEvent>* events) {
    core::SeededDice dice(dice_);  // D-054: the bot's own dice, never SeededDice(state_.dice)
    return step(side, action, dice, events);
}

core::ValidationResult Simulator::step(core::Side side, const core::GameAction& action, core::DiceSource& dice,
                                       std::vector<core::GameEvent>* events) {
    core::ValidationResult v = core::validate_action(state_, side, action);
    if (!v.ok()) return v;
    try {
        std::vector<core::GameEvent> out = core::apply_action(state_, side, action, dice, backup_);
        ++steps_;
        if (events != nullptr) events->insert(events->end(), out.begin(), out.end());
    } catch (const std::exception& e) {
        return core::ValidationResult::failure(std::string("engine error in the bot's simulation: ") + e.what());
    }
    return v;
}

core::ValidationResult Simulator::step_paced(core::Side side, const core::GameAction& action, core::DiceSource& dice) {
    core::ValidationResult v = core::validate_action(state_, side, action);
    if (!v.ok()) return v;
    try {
        (void)core::apply_action_paced(state_, side, action, dice, backup_);
        ++steps_;
    } catch (const std::exception& e) {
        return core::ValidationResult::failure(std::string("engine error in the bot's simulation: ") + e.what());
    }
    return v;
}

core::ValidationResult Simulator::step(const core::GameAction& action, std::vector<core::GameEvent>* events) {
    if (!state_.pending) return core::ValidationResult::failure("D-054: nothing is pending in the simulation");
    return step(state_.pending->side, action, events);
}

bool answer_take_to_the_skies(Simulator& sim, core::Side side, bool take, core::DiceSource* dice) {
    const auto answer = [&](const core::GameAction& a) {
        return (dice != nullptr ? sim.step(side, a, *dice) : sim.step(side, a)).ok();
    };
    const auto pending = [&]() -> const core::DecisionKind* {
        const core::GameState& s = sim.state();
        return s.pending && s.pending->side == side ? &s.pending->kind : nullptr;
    };
    if (const core::DecisionKind* k = pending()) {
        if (const auto* d = std::get_if<core::decision::TakeToTheSkies>(k)) {
            if (!answer(core::action::TakeToTheSkies{d->unit, take})) return false;
        }
    }
    // M115 (D-117): then 24.35's declaration: the bot never gains MOBILE (normal/flying.hpp).
    if (const core::DecisionKind* k = pending()) {
        if (const auto* d = std::get_if<core::decision::GainMobile>(k)) {
            if (!answer(core::action::GainMobile{d->unit, false})) return false;
        }
    }
    return true;
}

bool takes_to_the_skies_by_default(const core::GameState& state, core::UnitId unit) {
    const core::Unit* u = state.find_unit(unit);
    return u != nullptr && core::can_fly(*u) && core::has_hover(*u);
}

}  // namespace wh40k::ai
