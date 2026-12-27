#include "bot.hpp"

#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/engine/move_not_made.hpp"
#include "core/engine/movement.hpp"
#include "deploy_policy.hpp"
#include "normal/mission_actions.hpp"
#include "normal/normal_bot.hpp"
#include "state_hash.hpp"

namespace wh40k::ai {

namespace {

// Accepted by the engine and, for a commit, not going to be reverted (D-054). The first problem, if any.
std::optional<std::string> problem(const core::GameState& state, core::Side side, const core::GameAction& a) {
    if (core::is_template(a)) return "D-054: " + std::string(core::action_name(a)) + " is an unfilled template";
    const core::ValidationResult v = core::validate_action(state, side, a);
    if (!v.ok()) return v.reasons.front();
    // M182b (D-202): a rule's move or a rolled fight move with no model moved that would not stand is not made
    // (D-168, D-198): that commit ends the move, it is no revert.
    if (std::holds_alternative<core::action::CommitUnitMove>(a) && !core::commit_not_made(state)) {
        const std::vector<std::string> p = core::move_end_problems(state);
        if (!p.empty()) return p.front();
    }
    return std::nullopt;
}

}  // namespace

std::uint64_t decision_seed(const core::GameState& state) {
    Fnv1a h;
    h.u64(state_hash(state));
    h.u64(0x626f74ull);  // "bot": a seed apart from the hash itself
    return h.value();
}

namespace {

// M169 (D-176): the loop guard's hash (D-054): the state's, with the army rules' uses and persisting effects, which
// state_hash doesn't read, only when there are some (so every other state is guarded as before). Two optional rules
// used one after the other in one window change only those, and were taken for a loop at the third decision.
std::uint64_t loop_guard_hash(const core::GameState& state, std::uint64_t hash) {
    if (state.rule_uses.empty() && state.rule_effects.empty()) return hash;
    Fnv1a h;
    h.u64(hash);
    h.u64(0x72756c73ull);  // "ruls"
    h.u64(state.rule_uses.size());
    for (const core::RuleUse& u : state.rule_uses) {
        h.u64(u.record);
        h.u64(u.effect);
        h.u64(static_cast<std::uint64_t>(u.side));
        h.flag(u.unit.has_value());
        if (u.unit) h.u64(u.unit->v);
        h.u64(static_cast<std::uint64_t>(u.limit));
        h.flag(u.option.has_value());
        if (u.option) h.u64(*u.option);
    }
    h.u64(state.rule_effects.size());
    for (const core::ActiveRuleEffect& e : state.rule_effects) {
        h.u64(e.record);
        h.u64(e.effect);
        h.u64(static_cast<std::uint64_t>(e.side));
        h.flag(e.unit.has_value());
        if (e.unit) h.u64(e.unit->v);
        h.flag(e.option.has_value());
        if (e.option) h.u64(*e.option);
        h.u64(e.selected.size());
        for (const core::UnitId sel : e.selected) h.u64(sel.v);
        h.i32(e.wounds);
    }
    return h.value();
}

}  // namespace

Bot::Bot(BotConfig config) : config_(config) {}

void Bot::set_config(BotConfig config) {
    config_ = config;
    forget();
}

void Bot::forget() noexcept {
    memo_.clear();
    guard_.clear();
}

BotChoice Bot::decide(const core::GameState& state, core::Side side) {
    BotChoice out;
    if (!state.pending || state.pending->side != side) {
        out.stopped = true;
        out.problems.push_back("D-054: the bot has no decision to answer");
        out.reason = "Nothing to do";
        return out;
    }
    const std::uint64_t hash = state_hash(state);
    const bool looping = guard_.visit(loop_guard_hash(state, hash));
    std::vector<core::GameAction> legal = core::legal_actions(state, side);
    // D-099 (M97): the answers of stratagems the bot doesn't play are not its to take (as GameSession::legal_offered):
    // 15.05 Explosives answers the Shoot decision.
    // M108 (D-110), D-293: nor an action (16.01), unless its key is on (normal/mission_actions.hpp).
    // M147 (D-149): nor a record's optional re-roll or roll change (UseRule), M149 (D-151) a faction stratagem or a
    // 15.01.01 cost change (an optional rule), unless its M154 key is on (D-156: the chooser, normal/rule_chooser.hpp,
    // weighs them; with every key off the bot declines them, as M147-M153).
    const bool actions = !looping && normal::mission_actions_on(state, config_.move);
    std::erase_if(legal, [this, actions](const core::GameAction& a) {
        if (std::holds_alternative<core::action::StartAction>(a)) return !actions;
        if (std::holds_alternative<core::action::UseRule>(a)) return !(config_.move.rule_uses > 0.0);
        const auto* use = std::get_if<core::action::UseStratagem>(&a);
        if (use == nullptr) return false;
        if (use->discount.has_value() && !(config_.move.stratagem_discounts > 0.0)) return true;
        if (core::is_core_stratagem(use->stratagem)) return !config_.plays(use->stratagem);
        return !(config_.move.faction_stratagems > 0.0);
    });

    std::optional<PolicyResult> chosen;
    if (!looping && !legal.empty()) {
        if (!memo_.empty() && memo_.front().expect_hash == hash) {
            chosen = PolicyResult{memo_.front().action, memo_.front().reason, {}};
            memo_.erase(memo_.begin());
            ++memo_hits_;
        } else {
            memo_.clear();
            // D-081: the set-up step is answered before the policy, by the M77 heuristic (D-085: M74's Auto-place spots
            // in id order when the heuristic has no answer).
            std::optional<PolicyResult> deploy = heuristic_deploy_policy(state, side, legal, normal::cover_on(state, config_.move),
                                                                         config_.move.infiltrate > 0.0,  // D-108
                                                                         config_.move.army_rule_odds);   // D-156
            if (!deploy) deploy = deploy_policy(state, side, legal);
            if (deploy) {
                chosen = std::move(deploy);
            } else {
                chosen = normal_policy(state, side, legal, decision_seed(state), config_.move);
            }
            memo_ = std::move(chosen->rest);
            chosen->rest.clear();
        }
    }
    if (chosen && !problem(state, side, chosen->action)) {
        out.action = chosen->action;
        out.reason = chosen->reason;
        return out;
    }
    // The policy's answer isn't legal (or the bot is going round in circles): the fallback.
    memo_.clear();
    ++fallbacks_;
    const FallbackResult fb = fallback_action(state, side);
    if (!fb.action) {
        out.stopped = true;
        out.problems = fb.problems;
        if (chosen) {
            if (auto why = problem(state, side, chosen->action)) out.problems.insert(out.problems.begin(), *why);
        }
        out.reason = "The bot found no legal action and stopped";
        out.action = legal.empty() ? core::GameAction{core::action::EndShootStep{}} : legal.front();
        return out;
    }
    out.action = *fb.action;
    out.reason = (looping ? "Loop guard (D-054): " : "") + fb.reason;
    return out;
}

}  // namespace wh40k::ai
