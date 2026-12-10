#include "normal/rule_chooser.hpp"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/state/objectives.hpp"
#include "core/state/stratagems.hpp"
#include "fallback.hpp"
#include "normal/value.hpp"
#include "simulator.hpp"
#include "state_hash.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;

bool is_weighed_kind(const core::DecisionKind& k) {
    return std::holds_alternative<core::decision::UseStratagems>(k) || std::holds_alternative<core::decision::Shoot>(k) ||
           std::holds_alternative<core::decision::Consolidate>(k);
}

bool is_choice_kind(const core::DecisionKind& k) {
    return std::holds_alternative<core::decision::ChooseRuleOption>(k) ||
           std::holds_alternative<core::decision::SelectRuleTargets>(k);
}

// A use the chooser weighs: a record's (UseRule), a faction stratagem, or a use with a cost change (15.01.01).
bool is_record_answer(const GameAction& a) {
    if (std::holds_alternative<core::action::UseRule>(a)) return true;
    const auto* u = std::get_if<core::action::UseStratagem>(&a);
    return u != nullptr && (!core::is_core_stratagem(u->stratagem) || u->discount.has_value());
}

// The same use without its cost change.
core::action::UseStratagem plain(core::action::UseStratagem u) {
    u.discount.reset();
    return u;
}

// The unit the policy's own answer is about (its shooting or consolidating unit), if any.
std::optional<core::UnitId> policy_unit(const GameAction& policy) {
    if (const auto* s = std::get_if<core::action::Shoot>(&policy)) return s->unit;
    if (const auto* c = std::get_if<core::action::StartConsolidation>(&policy)) return c->unit;
    return std::nullopt;
}

// The lowest face among the dice an answer names (the window's faces), for one-die answers.
int lowest_face(const std::vector<int>& faces, const std::vector<std::size_t>& dice) {
    int low = 7;
    for (const std::size_t d : dice) {
        if (d < faces.size()) low = std::min(low, faces[d]);
    }
    return low;
}

std::uint64_t mix(std::uint64_t seed, std::uint64_t a, std::uint64_t b) {
    Fnv1a h;
    h.u64(seed);
    h.u64(a);
    h.u64(b);
    return h.value();
}

template <typename A>
std::optional<GameAction> first_of(const std::vector<GameAction>& legal) {
    for (const GameAction& a : legal) {
        if (std::holds_alternative<A>(a) && !core::is_template(a)) return a;
    }
    return std::nullopt;
}

// The playouts' answer to a decision: a roll made, a window declined, a unit selected to fight fights, a model returned
// is returned (the first listed set-up); otherwise the fallback's preferred answer (D-054), else the first legal one.
std::optional<GameAction> playout_answer(const GameState& s) {
    const core::DecisionKind& k = s.pending->kind;
    if (const auto* r = std::get_if<core::decision::RollDice>(&k)) return core::action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<core::decision::UseStratagems>(k)) return core::action::DeclineStratagems{};
    const std::vector<GameAction> legal = core::legal_actions(s, s.pending->side);
    if (std::holds_alternative<core::decision::SelectUnitToFight>(k)) {
        if (auto f = first_of<core::action::SelectToFight>(legal)) return f;
    }
    if (std::holds_alternative<core::decision::ReturnModel>(k)) {
        if (auto r = first_of<core::action::ReturnModel>(legal)) return r;
    }
    if (auto p = preferred_answer(s, legal)) return p;
    for (const GameAction& a : legal) {
        if (!core::is_template(a)) return a;
    }
    return std::nullopt;
}

// One playout from `origin`: the answer (and `follow`) with the answer's dice, then the rest of the phase with the
// playout's dice (the same for every answer: common random numbers). Its value, or nullopt when the answer is refused.
std::optional<double> run_playout(Simulator& sim, const GameState& origin, core::Side side, const GameAction& answer,
                                  const std::optional<GameAction>& follow, std::uint64_t answer_seed,
                                  std::uint64_t play_seed, double vp_rate) {
    sim.reset(origin, play_seed);
    core::DiceState answer_dice{answer_seed, 0};
    core::SeededDice dice(answer_dice);
    if (!sim.step_paced(side, answer, dice).ok()) return std::nullopt;
    if (follow) {
        const GameState& s = sim.state();
        if (s.pending && s.pending->side == side && s.pending->kind.index() == origin.pending->kind.index()) {
            (void)sim.step_paced(side, *follow, dice);
        }
    }
    sim.reseed(play_seed);
    const core::Phase phase = core::phase_of(origin.flow.stage);
    const int round = origin.flow.battle_round;
    const int turn = origin.flow.turn_in_round;
    for (std::size_t n = 0; n < kPlayoutSteps; ++n) {
        const GameState& s = sim.state();
        if (!s.pending || s.result) break;
        if (s.flow.battle_round != round || s.flow.turn_in_round != turn || core::phase_of(s.flow.stage) != phase) break;
        const std::optional<GameAction> a = playout_answer(s);
        if (!a || !sim.step(s.pending->side, *a).ok()) break;
    }
    return playout_value(sim.state(), side, vp_rate);
}

std::string answer_label(const GameState& state, const GameAction& a) {
    if (const auto* r = std::get_if<core::action::UseRule>(&a)) {
        std::string s = core::record_name(state, r->record);
        if (r->unit) s += " for " + client::unit_display_name(state, *r->unit);
        return s;
    }
    if (const auto* u = std::get_if<core::action::UseStratagem>(&a)) {
        std::string s = core::stratagem_label(state, u->stratagem) + " on " + client::unit_display_name(state, u->unit);
        if (u->discount) s += " (" + core::record_name(state, u->discount->record) + "'s cost change, 15.01.01)";
        return s;
    }
    if (const auto* c = std::get_if<core::action::ChooseRuleOption>(&a)) {
        return "option " + std::to_string(c->option + 1);
    }
    if (const auto* t = std::get_if<core::action::SelectRuleTargets>(&a)) {
        std::string s = "select";
        for (std::size_t i = 0; i < t->units.size(); ++i) s += (i == 0 ? " " : " + ") + client::unit_display_name(state, t->units[i]);
        return t->units.empty() ? "select none" : s;
    }
    return std::string(core::action_name(a));
}

// What a use limited to once per battle costs beyond its CP (own decision, D-156).
double limit_cost(const GameState& state, const GameAction& a) {
    const auto* r = std::get_if<core::action::UseRule>(&a);
    if (r == nullptr) return 0.0;
    const core::RuleBlockRef ref{r->record, r->effect, r->block};
    return core::record_effect(state, ref).limit == core::RuleLimit::OncePerBattle ? kOncePerBattleShare : 0.0;
}

}  // namespace

bool chooser_applies(const GameState& state, const std::vector<GameAction>& legal, const MoveWeights& weights) {
    if (!state.pending) return false;
    const core::DecisionKind& k = state.pending->kind;
    if (is_choice_kind(k)) return weights.rule_choices > 0.0 && legal.size() > 1;
    if (!is_weighed_kind(k)) return false;
    return std::any_of(legal.begin(), legal.end(), is_record_answer);
}

std::vector<GameAction> chooser_answers(const GameState& state, const std::vector<GameAction>& legal,
                                        const GameAction& policy, const MoveWeights& weights) {
    std::vector<GameAction> out;
    if (!state.pending) return out;
    const core::DecisionKind& k = state.pending->kind;
    const auto push = [&out, &policy](const GameAction& a) {
        if (out.size() < kMaxChooserAnswers && !(a == policy) && std::find(out.begin(), out.end(), a) == out.end()) {
            out.push_back(a);
        }
    };
    if (is_choice_kind(k)) {
        for (const GameAction& a : legal) {
            if (!core::is_template(a)) push(a);
        }
        return out;
    }
    const bool discounts = weights.stratagem_discounts > 0.0;
    // A use with a cost change in place of the same use without one: the same effect for less CP.
    const auto with_discount = [&](const core::action::UseStratagem& u) -> GameAction {
        if (discounts) {
            for (const GameAction& a : legal) {
                const auto* d = std::get_if<core::action::UseStratagem>(&a);
                if (d != nullptr && d->discount && plain(*d) == plain(u)) return a;
            }
        }
        return u;
    };
    if (const auto* p = std::get_if<core::action::UseStratagem>(&policy); p != nullptr && !p->discount) {
        const GameAction twin = with_discount(*p);
        if (!(twin == policy)) push(twin);  // the policy's own stratagem, for less CP
    }
    const std::optional<core::UnitId> unit = policy_unit(policy);
    const bool at_shoot = std::holds_alternative<core::decision::Shoot>(k);
    if (at_shoot && !unit) return out;  // a use at the Shoot step pays only before a shot (the policy fires none)
    std::vector<int> faces;  // the window's dice (a roll window's)
    if (std::holds_alternative<core::decision::UseStratagems>(k)) {
        if (const std::optional<core::WindowInfo> info = core::window_info(state)) faces = info->faces;
    }
    // Per re-roll or roll change (record, effect, block, unit): the listed answer with the most dice, then the lowest face.
    std::vector<const core::action::UseRule*> rules;
    for (const GameAction& a : legal) {
        const auto* r = std::get_if<core::action::UseRule>(&a);
        if (r == nullptr) continue;
        auto same = std::find_if(rules.begin(), rules.end(), [r](const core::action::UseRule* x) {
            return x->record == r->record && x->effect == r->effect && x->block == r->block && x->unit == r->unit;
        });
        if (same == rules.end()) {
            rules.push_back(r);
            continue;
        }
        if (r->dice.size() > (*same)->dice.size() ||
            (r->dice.size() == (*same)->dice.size() && lowest_face(faces, r->dice) < lowest_face(faces, (*same)->dice))) {
            *same = r;
        }
    }
    for (const core::action::UseRule* r : rules) push(*r);
    // Per faction stratagem its first three target sets (at the Shoot step only on the policy's shooting unit).
    std::vector<std::pair<core::Stratagem, int>> seen;
    for (const GameAction& a : legal) {
        const auto* u = std::get_if<core::action::UseStratagem>(&a);
        if (u == nullptr || u->discount || core::is_core_stratagem(u->stratagem)) continue;
        if (at_shoot && u->unit != *unit) continue;
        auto it = std::find_if(seen.begin(), seen.end(), [u](const auto& x) { return x.first == u->stratagem; });
        if (it == seen.end()) it = seen.insert(seen.end(), {u->stratagem, 0});
        if (it->second >= 3) continue;
        ++it->second;
        push(with_discount(*u));
    }
    return out;
}

double playout_value(const GameState& state, core::Side side, double vp_rate) {
    double v = 0.0;
    for (const core::Unit& u : state.units) {
        if (u.models.empty()) continue;
        double left = 0.0;  // model equivalents left: each model's wounds remaining over its W
        for (const core::Model& m : u.models) {
            const int w = core::wounds_characteristic(u, m);
            if (w > 0) left += static_cast<double>(m.wounds_remaining) / static_cast<double>(w);
        }
        const double share = unit_share(state, u, left);
        v += u.side == side ? share : -share;
    }
    if (vp_rate > 0.0 && state.mission) {
        const core::VpTally t = core::vp_tally(state);
        const std::size_t us = core::side_index(side);
        const std::size_t them = 1 - us;
        v += vp_rate * static_cast<double>((t.total[us] - t.kills[us]) - (t.total[them] - t.kills[them]));
    }
    return v + kCpShare * static_cast<double>(state.command_points[core::side_index(side)]);
}

std::optional<double> simulated_value(const GameState& state, core::Side side, const GameAction& answer,
                                      const std::optional<GameAction>& follow, std::uint64_t seed, int samples) {
    if (!state.pending) return std::nullopt;
    const double vp_rate = vp_share(state);
    Simulator sim(state, seed);
    double total = 0.0;
    for (int i = 0; i < samples; ++i) {
        const auto n = static_cast<std::uint64_t>(i);
        const std::optional<double> v = run_playout(sim, state, side, answer, follow, mix(seed, n, 0x616e73ull),
                                                    mix(seed, n, 0x706c6179ull), vp_rate);
        if (!v) return std::nullopt;
        total += *v;
    }
    return total / static_cast<double>(samples);
}

std::optional<RuleChoice> choose_rule_answer(const GameState& state, core::Side side, const std::vector<GameAction>& legal,
                                             const GameAction& policy, std::uint64_t seed, const MoveWeights& weights) {
    if (!chooser_applies(state, legal, weights)) return std::nullopt;
    const std::vector<GameAction> answers = chooser_answers(state, legal, policy, weights);
    if (answers.empty()) return std::nullopt;
    const int samples = std::clamp(static_cast<int>(weights.rule_samples), 1, kMaxRuleSamples);
    const std::uint64_t base = mix(seed, 0x63686f6full, 0);  // "choo": apart from the policy's own seed
    // At the Shoot or Consolidate decision a use leaves the decision pending: the policy's answer follows it.
    std::optional<GameAction> follow;
    if (!std::holds_alternative<core::decision::UseStratagems>(state.pending->kind) && !is_choice_kind(state.pending->kind)) {
        follow = policy;
    }
    const std::optional<double> stay = simulated_value(state, side, policy, std::nullopt, base, samples);
    if (!stay) return std::nullopt;  // the policy's answer is refused: Bot::decide falls back
    std::optional<RuleChoice> best;
    for (const GameAction& a : answers) {
        const std::optional<double> v = simulated_value(state, side, a, follow, base, samples);
        if (!v) continue;
        const double gain = *v - limit_cost(state, a) - *stay;
        if (gain > kChooserMinGain && (!best || gain > best->gain)) {
            char buf[96];
            std::snprintf(buf, sizeof buf, " (+%.3f over %s, %d playouts each; D-156)", gain,
                          std::string(core::action_name(policy)).c_str(), samples);
            best = RuleChoice{a, "Chooser: " + answer_label(state, a) + buf, gain};
        }
    }
    return best;
}

}  // namespace wh40k::ai::normal
