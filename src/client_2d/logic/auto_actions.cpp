#include "auto_actions.hpp"

#include <algorithm>
#include <string>
#include <variant>

#include "board_interaction.hpp"
#include "casualty_plan.hpp"
#include "core/engine/engine.hpp"
#include "core/rules/fight.hpp"
#include "core/state/flow.hpp"
#include "core/state/rule_record.hpp"
#include "fight_move_skip.hpp"

namespace wh40k::client {

bool is_skip(const core::GameAction& action) {
    using namespace core::action;
    return std::holds_alternative<EndShootStep>(action) || std::holds_alternative<EndChargeStep>(action) ||
           std::holds_alternative<EndPileIns>(action) || std::holds_alternative<EndConsolidations>(action) ||
           std::holds_alternative<PassFight>(action) || std::holds_alternative<SkipPileIn>(action);
}

std::optional<core::GameAction> lone_skip(const std::vector<core::GameAction>& legal) {
    if (legal.size() != 1 || !is_skip(legal.front())) return std::nullopt;
    return legal.front();
}

std::optional<core::GameAction> pointless_window_decline(const core::GameState& state,
                                                         const std::vector<core::GameAction>& legal) {
    if (!state.pending || !std::holds_alternative<core::decision::UseStratagems>(state.pending->kind)) {
        return std::nullopt;
    }
    if (legal.empty() || !std::holds_alternative<core::action::DeclineStratagems>(legal.front())) return std::nullopt;
    const std::optional<core::WindowInfo> w = core::window_info(state);
    if (!w || w->timing != core::WindowTiming::StartOfPhase) return std::nullopt;
    if (core::phase_of(state.flow.stage) != core::Phase::Fight) return std::nullopt;
    // A rule's use there can act beyond the fights (Demagogue ends a unit's battle-shock before the phase's control
    // check): it is declined only when all it does is modify attacks (Chance for Glory's melee S, A, AP and D).
    const auto attacks_only = [&](const core::GameAction& a) {
        const auto* use = std::get_if<core::action::UseRule>(&a);
        if (use == nullptr) return true;
        if (!state.army_rules || use->record >= state.army_rules->records.size()) return false;
        const core::RuleRecord& record = state.army_rules->records[use->record];
        if (use->effect >= record.effects.size()) return false;
        const core::RecordEffect& effect = record.effects[use->effect];
        return effect.steps.empty() && !effect.blocks.empty() &&
               std::all_of(effect.blocks.begin(), effect.blocks.end(), [](const core::RecordBlock& b) {
                   const auto* m = std::get_if<core::RecordModify>(&b);
                   return m != nullptr && m->attacks.type.has_value();
               });
    };
    if (!std::all_of(legal.begin(), legal.end(), attacks_only)) return std::nullopt;
    // 12.01: no unit of either side is eligible to fight, so the phase has no fight a stratagem or rule could change.
    const bool any_fight = std::any_of(state.units.begin(), state.units.end(),
                                       [&](const core::Unit& u) { return core::eligible_to_fight(state, u); });
    if (any_fight) return std::nullopt;
    return legal.front();
}

namespace {

// Whether a record in play (a rule's trigger or a stratagem's WHEN) acts when a unit is selected to fight (12.04).
bool selected_to_fight_rules(const core::GameState& state) {
    if (!state.army_rules) return false;
    const auto has = [](const core::RecordOn& on) {
        return std::find(on.on.begin(), on.on.end(), core::RecordTrigger::SelectedToFight) != on.on.end();
    };
    for (const core::RuleRecord& r : state.army_rules->records) {
        if (r.stratagem && has(r.stratagem->when)) return true;
        for (const core::RecordEffect& e : r.effects) {
            if (e.trigger && has(*e.trigger)) return true;
        }
    }
    return false;
}

}  // namespace

std::optional<core::GameAction> idle_fight_pass(const core::GameState& state, const std::vector<core::GameAction>& legal) {
    if (!state.pending || !std::holds_alternative<core::decision::SelectUnitToFight>(state.pending->kind)) {
        return std::nullopt;
    }
    std::optional<core::GameAction> pass;
    bool any_unit = false;
    for (const core::GameAction& a : legal) {
        if (std::holds_alternative<core::action::PassFight>(a)) {
            pass = a;
        } else if (const auto* sel = std::get_if<core::action::SelectToFight>(&a)) {
            any_unit = true;
            if (!idle_fighter_reason(state, sel->unit)) return std::nullopt;  // one has something to attack
        } else {
            return std::nullopt;  // something else to do
        }
    }
    if (!pass || !any_unit || selected_to_fight_rules(state)) return std::nullopt;
    return pass;
}

std::vector<std::string> window_offer_keys(const std::vector<core::GameAction>& legal) {
    std::vector<std::string> keys;
    for (const core::GameAction& a : legal) {
        if (std::holds_alternative<core::action::DeclineStratagems>(a)) continue;
        if (const auto* use = std::get_if<core::action::UseStratagem>(&a)) {
            keys.push_back("s" + std::to_string(static_cast<unsigned>(use->stratagem)));
        } else if (const auto* rule = std::get_if<core::action::UseRule>(&a)) {
            keys.push_back("r" + std::to_string(rule->record) + "/" + std::to_string(rule->effect));
        } else {
            keys.push_back("?");
        }
    }
    std::sort(keys.begin(), keys.end());
    keys.erase(std::unique(keys.begin(), keys.end()), keys.end());
    return keys;
}

namespace {

bool same_moment(const core::GameState& state, const core::WindowInfo& w, const QuietWindows& q) {
    return state.pending->side == q.side && state.flow.battle_round == q.round &&
           core::phase_of(state.flow.stage) == q.phase && w.timing == q.timing &&
           (q.turn ? state.flow.battle_round > 0 && core::turn_side(state) == *q.turn : true);
}

}  // namespace

std::optional<QuietWindows> quiet_windows_for(const core::GameState& state, const std::vector<core::GameAction>& legal) {
    if (!state.pending || !std::holds_alternative<core::decision::UseStratagems>(state.pending->kind)) {
        return std::nullopt;
    }
    const std::optional<core::WindowInfo> w = core::window_info(state);
    if (!w || w->roll) return std::nullopt;  // a roll's window is that roll's
    // A moment that comes once a phase or turn asks once anyway.
    using T = core::WindowTiming;
    if (w->timing == T::EndOfPhase || w->timing == T::StartOfPhase || w->timing == T::StartOfBattleRound ||
        w->timing == T::StartOfTurn || w->timing == T::EndOfTurn || w->timing == T::CommandAbilities ||
        w->timing == T::StartOfMoveUnits) {
        return std::nullopt;
    }
    QuietWindows q;
    q.side = state.pending->side;
    q.round = state.flow.battle_round;
    if (state.flow.battle_round > 0) q.turn = core::turn_side(state);
    q.phase = core::phase_of(state.flow.stage);
    q.timing = w->timing;
    q.offers = window_offer_keys(legal);
    if (std::find(q.offers.begin(), q.offers.end(), "?") != q.offers.end()) return std::nullopt;
    return q;
}

std::optional<core::GameAction> quiet_window_decline(const core::GameState& state,
                                                     const std::vector<core::GameAction>& legal,
                                                     const QuietWindows& quiet) {
    if (!state.pending || !std::holds_alternative<core::decision::UseStratagems>(state.pending->kind)) {
        return std::nullopt;
    }
    if (legal.empty() || !std::holds_alternative<core::action::DeclineStratagems>(legal.front())) return std::nullopt;
    const std::optional<core::WindowInfo> w = core::window_info(state);
    if (!w || w->roll || !same_moment(state, *w, quiet)) return std::nullopt;
    for (const std::string& k : window_offer_keys(legal)) {
        if (!std::binary_search(quiet.offers.begin(), quiet.offers.end(), k)) return std::nullopt;
    }
    return legal.front();
}

std::optional<core::GameAction> next_auto_action(const core::GameState& state,
                                                 const std::vector<core::GameAction>& legal,
                                                 AutoSettings settings) {
    if (!settings.quiet.empty() && state.pending && !settings.bot_controlled[core::side_index(state.pending->side)]) {
        for (const QuietWindows& quiet : settings.quiet) {
            if (auto decline = quiet_window_decline(state, legal, quiet)) return decline;  // D-282
        }
    }
    if (settings.skip_empty_steps) {
        if (auto skip = lone_skip(legal)) return skip;
        if (auto skip = pointless_fight_step_skip(state, legal)) return skip;  // D-047
        // D-185 (item 4): a human's window at the start of a Fight phase in which nothing can fight; a human's Fight
        // step selection when every unit left has nothing to attack (the Appendix's pass).
        if (state.pending && !settings.bot_controlled[core::side_index(state.pending->side)]) {
            if (auto decline = pointless_window_decline(state, legal)) return decline;
            if (auto pass = idle_fight_pass(state, legal)) return pass;
        }
    }
    // D-082 part 2 (M76): "Auto-place the rest": the first fully specified DeployUnit, which D-081 lists first for the
    // lowest-id unit with a legal spot (a unit without one has CannotSetUp instead, which this never picks).
    if (state.pending && std::holds_alternative<core::decision::DeployUnits>(state.pending->kind)) {
        const std::size_t side = core::side_index(state.pending->side);
        if (settings.auto_deploy[side] && !settings.bot_controlled[side]) {
            for (const core::GameAction& a : legal) {
                const auto* d = std::get_if<core::action::DeployUnit>(&a);
                if (d != nullptr && !d->models.empty()) return a;
            }
        }
        return std::nullopt;
    }
    if (settings.auto_allocate && state.pending && !settings.bot_controlled[core::side_index(state.pending->side)]) {
        if (std::holds_alternative<core::decision::DeclareAllocationOrder>(state.pending->kind) && !legal.empty()) {
            return legal.front();  // 05.03: the first legal order, as the panel offers first
        }
        if (const auto* d = std::get_if<core::decision::OrderCasualties>(&state.pending->kind)) {
            return CasualtyPlan(state, d->target).action();  // 05.04: the default casualty order (D-058)
        }
    }
    return std::nullopt;
}

std::vector<core::GameAction> run_auto_actions(GameSession& session, AutoSettings settings,
                                               const std::function<bool(const core::GameAction&)>& submit,
                                               std::size_t limit) {
    std::vector<core::GameAction> done;
    while (done.size() < limit && session.pending()) {
        // D-099 (M97): the answers the side is offered (a declined stratagem's are not: the empty-step skip holds).
        const std::optional<core::GameAction> next = next_auto_action(session.state(), session.legal_offered(), settings);
        if (!next) break;
        const bool ok = submit ? submit(*next) : session.submit(*next).ok();
        if (!ok) break;
        done.push_back(*next);
    }
    return done;
}

bool is_set_up(const core::GameAction& action) {
    return std::holds_alternative<core::action::DeployUnit>(action) || std::holds_alternative<core::action::CannotSetUp>(action);
}

std::vector<core::GameAction> run_auto_actions_grouped(GameSession& session, AutoSettings settings, UndoGroups& groups,
                                                       const std::function<bool(const core::GameAction&)>& submit,
                                                       std::size_t limit) {
    return run_auto_actions(
        session, settings,
        [&](const core::GameAction& a) {
            if (is_set_up(a)) {
                groups.end(session.history().size());  // the group so far (dropped if it added nothing)
                groups.begin(session.history().size(), InputOwner::Human);
            }
            return submit ? submit(a) : session.submit(a).ok();
        },
        limit);
}

std::vector<core::UnitId> units_that_can_still_shoot(const std::vector<core::GameAction>& legal) {
    std::vector<core::UnitId> out;
    for (const core::GameAction& a : legal) {
        const auto* s = std::get_if<core::action::Shoot>(&a);
        if (s == nullptr || std::find(out.begin(), out.end(), s->unit) != out.end()) continue;
        out.push_back(s->unit);
    }
    return out;
}

}  // namespace wh40k::client
