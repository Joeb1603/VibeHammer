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

core::ValidationResult Simulator::step(const core::GameAction& action, std::vector<core::GameEvent>* events) {
    if (!state_.pending) return core::ValidationResult::failure("D-054: nothing is pending in the simulation");
    return step(state_.pending->side, action, events);
}

bool answer_take_to_the_skies(Simulator& sim, core::Side side, bool take, core::DiceSource* dice) {
    const core::GameState& s = sim.state();
    if (!s.pending || s.pending->side != side) return true;
    const auto* d = std::get_if<core::decision::TakeToTheSkies>(&s.pending->kind);
    if (d == nullptr) return true;
    const core::GameAction answer = core::action::TakeToTheSkies{d->unit, take};
    return (dice != nullptr ? sim.step(side, answer, *dice) : sim.step(side, answer)).ok();
}

bool takes_to_the_skies_by_default(const core::GameState& state, core::UnitId unit) {
    const core::Unit* u = state.find_unit(unit);
    return u != nullptr && core::can_fly(*u) && core::has_hover(*u);
}

}  // namespace wh40k::ai
