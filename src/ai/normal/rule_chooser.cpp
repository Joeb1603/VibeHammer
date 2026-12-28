#include "normal/rule_chooser.hpp"

#include <algorithm>
#include <cstdio>
#include <limits>
#include <tuple>
#include <utility>
#include <variant>

#include "core/engine/engine.hpp"
#include "core/rules/characteristics.hpp"
#include "core/rules/record_effects.hpp"
#include "core/rules/record_stratagems.hpp"
#include "core/rules/shooting.hpp"
#include "core/state/objectives.hpp"
#include "core/state/queries.hpp"
#include "core/state/stratagems.hpp"
#include "auto_charge_move.hpp"
#include "auto_fight_move.hpp"
#include "fallback.hpp"
#include "normal/fight.hpp"
#include "normal/rule_positions.hpp"
#include "normal/value.hpp"
#include "shot_plan.hpp"
#include "simulator.hpp"
#include "state_hash.hpp"
#include "unit_style.hpp"

namespace wh40k::ai::normal {

namespace {

using core::GameAction;
using core::GameState;

bool is_pile_in_kind(const core::DecisionKind& k) {
    return std::holds_alternative<core::decision::PileIn>(k) || std::holds_alternative<core::decision::OverrunPileIn>(k);
}

// M182b (D-202): with the pile_in_chooser key on, the Pile In decision and an Overrun's additional pile-in (12.06) too,
// where a pile_in_step stratagem is offered (D-198 section 4: DEVOUT PUSH).
bool is_weighed_kind(const core::DecisionKind& k, const MoveWeights& weights) {
    return std::holds_alternative<core::decision::UseStratagems>(k) || std::holds_alternative<core::decision::Shoot>(k) ||
           std::holds_alternative<core::decision::Consolidate>(k) || (weights.pile_in_chooser > 0.0 && is_pile_in_kind(k));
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

// The unit the policy's own answer is about (its shooting, consolidating or, M182b, piling-in unit), if any.
std::optional<core::UnitId> policy_unit(const GameAction& policy) {
    if (const auto* s = std::get_if<core::action::Shoot>(&policy)) return s->unit;
    if (const auto* c = std::get_if<core::action::StartConsolidation>(&policy)) return c->unit;
    if (const auto* p = std::get_if<core::action::StartPileIn>(&policy)) return p->unit;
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

// The shot playout_shot picks for one unit from its plan: every weapon at the enemy unit most of its options reach (the
// lowest id on a tie: options come in a fixed order); none when that isn't legal.
std::optional<core::action::Shoot> shot_of_plan(const GameState& state, const client::ShotPlan& plan) {
    std::vector<std::pair<core::UnitId, int>> counts;
    for (const client::ShotOption& o : plan.options()) {
        auto it = std::find_if(counts.begin(), counts.end(),
                               [&o](const auto& c) { return c.first == o.declaration.target; });
        if (it == counts.end()) it = counts.insert(counts.end(), {o.declaration.target, 0});
        ++it->second;
    }
    std::optional<std::pair<core::UnitId, int>> best;
    for (const auto& c : counts) {
        if (!best || c.second > best->second || (c.second == best->second && c.first < best->first)) best = c;
    }
    if (!best) return std::nullopt;
    core::action::Shoot shot = plan.every_weapon_at(best->first);
    if (shot.shots.empty() || !core::validate_action(state, state.pending->side, GameAction{shot}).ok()) return std::nullopt;
    return shot;
}

// The playouts' answer to a decision: a roll made, a window declined, a unit selected to fight fights, a model returned
// is returned (the first listed set-up); M169 (D-176): to the end of the turn, a unit shoots (playout_shot), and with
// the rule's surges a rule's surge move is started; otherwise the fallback's preferred answer (D-054), else the first
// legal one.
std::optional<GameAction> playout_answer(const GameState& s, const PlayoutPolicy& policy) {
    const core::DecisionKind& k = s.pending->kind;
    if (const auto* r = std::get_if<core::decision::RollDice>(&k)) return core::action::RollDice{r->roll, r->unit};
    if (std::holds_alternative<core::decision::UseStratagems>(k)) return core::action::DeclineStratagems{};
    if (std::holds_alternative<core::decision::Shoot>(k)) {
        // M214 (D-245): the Shoot step's templates (10.02: every unit's and type's options) are not listed: the first
        // unit with a shot is enough, and without one the step ends (the fallback's preferred answer).
        if (policy.turn) {
            if (auto shot = playout_shot(s)) return GameAction{std::move(*shot)};
        }
        return core::action::EndShootStep{};
    }
    LegalAnswers legal(s);  // M214 (D-245): listed only where they are read
    if (std::holds_alternative<core::decision::SelectUnitToFight>(k)) {
        if (auto f = first_of<core::action::SelectToFight>(legal.list())) return f;
    }
    if (std::holds_alternative<core::decision::ReturnModel>(k)) {
        if (auto r = first_of<core::action::ReturnModel>(legal.list())) return r;
    }
    if (policy.rule_surges && rule_surge_offered(s)) {
        // As decide_surge_move (normal/flying.cpp): an offer whose move didn't stand (its roll standing, D-005) and a
        // unit out of coherency (03.03) make no surge move; restarting one would reset it again and again until the
        // playout's step cap, short of the turn's end.
        const auto& d = std::get<core::decision::SurgeMove>(k);
        const core::Unit* u = s.find_unit(d.unit);
        const bool retry = s.flow.surges.front().distance_in.has_value();
        const bool coherent = u != nullptr && [&] {
            const core::CoherencyResult c = core::unit_coherency(*u);
            return c.isolated.empty() && c.too_far.empty();
        }();
        if (!retry && coherent) {
            if (auto start = first_of<core::action::StartSurgeMove>(legal.list())) return start;
        }
    }
    if (auto p = preferred_answer(s, legal)) return p;
    for (const GameAction& a : legal.list()) {
        if (!core::is_template(a)) return a;
    }
    return std::nullopt;
}

// M182b (D-202): a pile-in or consolidation just started (no model moved yet), as the bot makes it (D-050's auto move).
bool fight_move_to_make(const GameState& s) {
    return s.flow.move && (s.flow.move->type == core::MoveType::PileIn || s.flow.move->type == core::MoveType::Consolidation) &&
           client::auto_fight_move_available(s);
}

// M169 (D-176): a surge move just started (no model moved yet), as the bot makes it with its rule_positions key on.
bool surge_move_to_make(const GameState& s) {
    return std::holds_alternative<core::decision::MoveModels>(s.pending->kind) && s.flow.move &&
           s.flow.move->type == core::MoveType::Surge && s.flow.move->paths.empty();
}

// One playout from `origin`: the answer (and `follow`) with the answer's dice, then the rest of the phase (M169, D-176:
// or of the turn and the next turn's Command phase, turn_playout_over) with the playout's dice (the same for every
// answer: common random numbers). Its value, or nullopt when the answer is refused; `steps` counts the engine steps it
// took (M182b, D-202: the chooser's budget).
std::optional<double> run_playout(Simulator& sim, const GameState& origin, core::Side side, const GameAction& answer,
                                  const std::optional<GameAction>& follow, std::uint64_t answer_seed,
                                  std::uint64_t play_seed, double vp_rate, const PlayoutPolicy& policy,
                                  std::size_t& steps) {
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
    const std::size_t cap = policy.turn ? kTurnPlayoutSteps : kPlayoutSteps;
    std::optional<core::UnitId> surged;  // M169 (D-176): the auto move is made once per surge move
    // M182b (D-202): ... and once per fight move (a unit's 12.06 additional pile-in is a move of its own)
    std::vector<std::tuple<core::UnitId, core::MoveType, bool>> fought;
    for (std::size_t n = 0; n < cap; ++n, ++steps) {
        const GameState& s = sim.state();
        if (!s.pending || s.result) break;
        if (policy.turn) {
            if (turn_playout_over(s, round, turn)) break;
        } else if (s.flow.battle_round != round || s.flow.turn_in_round != turn ||
                   core::phase_of(s.flow.stage) != phase) {
            break;
        }
        if (policy.rule_surges && surge_move_to_make(s) && surged != s.flow.move->unit) {
            // M169 (D-176): the surge move by the charge's auto move (D-056), as the bot's continue_charge_move; the
            // commit (or reset) is then the fallback's.
            surged = s.flow.move->unit;
            const core::Side mover = s.pending->side;
            const client::AutoChargeMove am = client::auto_charge_move(move_origin(s));
            if (am.ok()) {
                for (const GameAction& m : am.moves) {
                    if (!sim.step(mover, m).ok()) break;
                }
            }
            continue;
        }
        if (policy.fight_moves && fight_move_to_make(s)) {
            // M182b (D-202): a pile-in or consolidation by D-050's auto move, as the bot's continue_fight_move makes it
            // (a rolled distance too, D-198); the commit (or, where it can't stand, the reset or the "not made" commit)
            // is then the fallback's. Once per move: a reverted move is not tried again.
            const bool overrun = s.flow.move->type == core::MoveType::PileIn && s.flow.fight &&
                                 s.flow.fight->unit == s.flow.move->unit && s.flow.fight->overrun_pile_in_pending;
            const std::tuple<core::UnitId, core::MoveType, bool> key{s.flow.move->unit, s.flow.move->type, overrun};
            if (std::find(fought.begin(), fought.end(), key) == fought.end()) {
                fought.push_back(key);
                const core::Side mover = s.pending->side;
                const client::AutoFightMove am = client::auto_fight_move(s);
                if (am.ok()) {
                    for (const GameAction& m : am.moves) {
                        ++steps;
                        if (!sim.step(mover, m).ok()) break;
                    }
                }
                continue;
            }
        }
        const std::optional<GameAction> a = playout_answer(s, policy);
        if (!a || !sim.step(s.pending->side, *a).ok()) break;
    }
    return playout_value(sim.state(), side, vp_rate, policy.offboard);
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

// M211 (D-241): whether `u` is a faction stratagem's use whose effect lets enemy units engaged with its unit be selected
// as targets (D-240's targets_unengaged block).
bool unlocks_targets(const GameState& state, const core::action::UseStratagem& u) {
    const std::optional<std::uint32_t> i = core::stratagem_record(u.stratagem);
    if (!i || !state.army_rules || *i >= state.army_rules->records.size()) return false;
    const std::vector<core::RecordEffect>& effects = state.army_rules->records[*i].effects;
    return std::any_of(effects.begin(), effects.end(), [](const core::RecordEffect& e) {
        return std::any_of(e.blocks.begin(), e.blocks.end(), [](const core::RecordBlock& b) {
            return std::holds_alternative<core::RecordTargetsUnengaged>(b);
        });
    });
}

}  // namespace

bool turn_playout_over(const GameState& s, int round, int turn) {
    const int at = s.flow.battle_round * 2 + s.flow.turn_in_round;
    const int from = round * 2 + turn;
    if (at <= from) return false;
    if (at > from + 1) return true;
    return s.flow.stage >= core::Stage::StartOfMovementPhase && s.flow.stage <= core::Stage::EndOfBattleRound;
}

PlayoutPolicy playout_policy(const MoveWeights& weights) {
    return PlayoutPolicy{weights.chooser_turn > 0.0, weights.rule_positions > 0.0, weights.playout_moves > 0.0,
                         weights.playout_offboard > 0.0};
}

std::optional<core::action::Shoot> playout_shot(const GameState& state) {
    if (!state.pending || !std::holds_alternative<core::decision::Shoot>(state.pending->kind)) return std::nullopt;
    for (const core::Unit& u : state.units) {
        if (u.side != state.pending->side) continue;
        for (const core::ShootingType type : core::eligible_shooting_types(state, u)) {
            const client::ShotPlan plan(state, u.id, type);
            // The first type with a template (10.02's listing: a shot option, or a rule used as the unit is selected).
            if (plan.options().empty() && !core::places_target_marker(state, u)) continue;
            if (auto shot = shot_of_plan(state, plan)) return shot;
            break;
        }
    }
    return std::nullopt;
}

std::optional<core::action::Shoot> playout_shot(const GameState& state, const std::vector<GameAction>& legal) {
    if (!state.pending) return std::nullopt;
    std::vector<core::UnitId> tried;
    for (const GameAction& a : legal) {
        const auto* t = std::get_if<core::action::Shoot>(&a);
        if (t == nullptr || !t->shots.empty()) continue;  // the Shoot templates: a unit and a shooting type
        if (std::find(tried.begin(), tried.end(), t->unit) != tried.end()) continue;  // its first offered type only
        tried.push_back(t->unit);
        if (state.find_unit(t->unit) == nullptr) continue;
        if (auto shot = shot_of_plan(state, client::ShotPlan(state, t->unit, t->type))) return shot;
    }
    return std::nullopt;
}

bool chooser_applies(const GameState& state, const std::vector<GameAction>& legal, const MoveWeights& weights) {
    if (!state.pending) return false;
    const core::DecisionKind& k = state.pending->kind;
    if (is_choice_kind(k)) return weights.rule_choices > 0.0 && legal.size() > 1;
    if (!is_weighed_kind(k, weights)) return false;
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
    // A use at the Shoot step pays only before a shot (the policy fires none); M182b (D-202): a pile_in_step stratagem
    // only before a pile-in, so only on the unit the policy piles in (none when it piles none in).
    const bool at_shoot = std::holds_alternative<core::decision::Shoot>(k) || is_pile_in_kind(k);
    if (at_shoot && !unit) return out;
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
        if (weights.unlock_targets > 0.0 && unlocks_targets(state, *u)) continue;  // M211 (D-241): unlocked_lines
        auto it = std::find_if(seen.begin(), seen.end(), [u](const auto& x) { return x.first == u->stratagem; });
        if (it == seen.end()) it = seen.insert(seen.end(), {u->stratagem, 0});
        if (it->second >= 3) continue;
        ++it->second;
        push(with_discount(*u));
    }
    return out;
}

double playout_value(const GameState& state, core::Side side, double vp_rate, bool offboard) {
    double v = 0.0;
    const auto add = [&](const core::Unit& u) {
        if (u.models.empty()) return;
        double left = 0.0;  // model equivalents left: each model's wounds remaining over its W
        for (const core::Model& m : u.models) {
            const int w = core::wounds_characteristic(u, m);
            if (w > 0) left += static_cast<double>(m.wounds_remaining) / static_cast<double>(w);
        }
        const double share = unit_share(state, u, left);
        v += u.side == side ? share : -share;
    };
    for (const core::Unit& u : state.units) add(u);
    if (offboard) {
        // M182b (D-202): a unit in Strategic Reserves or embarked is kept, not lost (its share as value.hpp weighs it
        // against the units on the battlefield).
        for (const core::Unit& u : state.reserves) add(u);
        for (const core::EmbarkedUnit& e : state.embarked) add(e.unit);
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
                                      const std::optional<GameAction>& follow, std::uint64_t seed, int samples,
                                      const PlayoutPolicy& policy) {
    if (!state.pending) return std::nullopt;
    const double vp_rate = vp_share(state);
    Simulator sim(state, seed);
    double total = 0.0;
    std::size_t steps = 0;
    for (int i = 0; i < samples; ++i) {
        const auto n = static_cast<std::uint64_t>(i);
        const std::optional<double> v = run_playout(sim, state, side, answer, follow, mix(seed, n, 0x616e73ull),
                                                    mix(seed, n, 0x706c6179ull), vp_rate, policy, steps);
        if (!v) return std::nullopt;
        total += *v;
    }
    return total / static_cast<double>(samples);
}

namespace {

// M182b (D-202): the chooser's budget (the PLAN's ruling 6). Every answer (the policy's first) is played out sample by
// sample, each sample's playouts with the same seeds as simulated_value's, so each answer's mean over the samples played
// is the mean simulated_value gives over that many; once two rounds are played no further round starts if the last
// round's work would take the total past `budget`. The work is counted in unit-steps: the playouts' steps (their
// decisions answered) times the units on the battlefield at the decision, since a step's work (a unit's shooting, a
// fight) grows with the armies. Each value (nullopt: the engine refuses the answer) is the mean over the rounds played,
// returned in `rounds`.
std::vector<std::optional<double>> budgeted_values(const GameState& state, core::Side side,
                                                   const std::vector<GameAction>& answers,
                                                   const std::vector<std::optional<GameAction>>& follows,
                                                   std::uint64_t seed, int samples, const PlayoutPolicy& policy,
                                                   double budget, int& rounds) {
    const double vp_rate = vp_share(state);
    Simulator sim(state, seed);
    std::vector<double> totals(answers.size(), 0.0);
    std::vector<bool> refused(answers.size(), false);
    const auto units = static_cast<double>(std::max<std::ptrdiff_t>(
        1, std::count_if(state.units.begin(), state.units.end(), [](const core::Unit& u) { return !u.models.empty(); })));
    std::size_t spent = 0;
    std::size_t last = 0;
    rounds = 0;
    for (int i = 0; i < samples; ++i) {
        if (rounds >= kMinBudgetRounds && static_cast<double>(spent + last) * units > budget) break;
        const auto n = static_cast<std::uint64_t>(i);
        std::size_t round_steps = 0;
        for (std::size_t a = 0; a < answers.size(); ++a) {
            if (refused[a]) continue;
            const std::optional<double> v = run_playout(sim, state, side, answers[a], follows[a], mix(seed, n, 0x616e73ull),
                                                        mix(seed, n, 0x706c6179ull), vp_rate, policy, round_steps);
            if (!v) {
                refused[a] = true;
                continue;
            }
            totals[a] += *v;
        }
        spent += round_steps;
        last = round_steps;
        ++rounds;
    }
    std::vector<std::optional<double>> out(answers.size());
    for (std::size_t a = 0; a < answers.size(); ++a) {
        if (!refused[a] && rounds > 0) out[a] = totals[a] / static_cast<double>(rounds);
    }
    return out;
}

}  // namespace

std::vector<RuleLine> unlocked_lines(const GameState& state, core::Side side, const std::vector<GameAction>& legal,
                                     std::uint64_t seed, const MoveWeights& weights, const ShotPlanner& plan) {
    std::vector<RuleLine> out;
    if (!(weights.unlock_targets > 0.0) || !state.pending ||
        !std::holds_alternative<core::decision::Shoot>(state.pending->kind)) {
        return out;
    }
    std::size_t tried = 0;  // each use tried plans the side's whole shooting, whether or not it unlocks a shot
    for (const GameAction& a : legal) {
        if (tried >= kMaxUnlocks) break;
        const auto* u = std::get_if<core::action::UseStratagem>(&a);
        if (u == nullptr || u->discount || !unlocks_targets(state, *u)) continue;
        ++tried;
        GameAction use = *u;
        if (weights.stratagem_discounts > 0.0) {  // the same use for less CP, where the side has a change for it
            const auto twin = std::find_if(legal.begin(), legal.end(), [u](const GameAction& x) {
                const auto* d = std::get_if<core::action::UseStratagem>(&x);
                return d != nullptr && d->discount && plain(*d) == plain(*u);
            });
            if (twin != legal.end()) use = *twin;
        }
        Simulator sim(state, seed);
        core::DiceState dice_state{seed, 0};
        core::SeededDice dice(dice_state);
        if (!sim.step_paced(side, use, dice).ok()) continue;
        const GameState& after = sim.state();
        if (!after.pending || after.pending->side != side ||
            !std::holds_alternative<core::decision::Shoot>(after.pending->kind)) {
            continue;
        }
        const std::optional<core::action::Shoot> shot = plan(after);
        // The shot has to need the use: refused as things stand, taken once it is used.
        if (!shot || core::validate_action(state, side, *shot).ok()) continue;
        out.push_back({std::move(use), GameAction{*shot}});
    }
    return out;
}

std::optional<RuleChoice> choose_rule_answer(const GameState& state, core::Side side, const std::vector<GameAction>& legal,
                                             const GameAction& policy, std::uint64_t seed, const MoveWeights& weights,
                                             const std::vector<RuleLine>& lines) {
    if (!chooser_applies(state, legal, weights)) return std::nullopt;
    std::vector<GameAction> answers = chooser_answers(state, legal, policy, weights);
    const std::size_t shared = answers.size();  // M211 (D-241): then `lines`, each with its own action to follow
    for (const RuleLine& l : lines) answers.push_back(l.answer);
    if (answers.empty()) return std::nullopt;
    const int samples = std::clamp(static_cast<int>(weights.rule_samples), 1, kMaxRuleSamples);
    const std::uint64_t base = mix(seed, 0x63686f6full, 0);  // "choo": apart from the policy's own seed
    // At the Shoot, Consolidate or (M182b) Pile In decision a use leaves the decision pending: the policy's answer
    // follows it.
    std::optional<GameAction> follow;
    if (!std::holds_alternative<core::decision::UseStratagems>(state.pending->kind) && !is_choice_kind(state.pending->kind)) {
        follow = policy;
    }
    std::vector<std::optional<GameAction>> follows(shared, follow);
    for (const RuleLine& l : lines) follows.push_back(l.follow);
    const PlayoutPolicy play = playout_policy(weights);  // M169 (D-176)
    // values[0] the policy's answer, then each of `answers`.
    std::vector<std::optional<double>> values;
    int used = samples;
    if (weights.chooser_budget > 0.0) {
        std::vector<GameAction> all{policy};
        all.insert(all.end(), answers.begin(), answers.end());
        std::vector<std::optional<GameAction>> then{std::nullopt};
        then.insert(then.end(), follows.begin(), follows.end());
        values = budgeted_values(state, side, all, then, base, samples, play, weights.chooser_budget, used);
    } else {
        values.push_back(simulated_value(state, side, policy, std::nullopt, base, samples, play));
        if (!values.front()) return std::nullopt;
        for (std::size_t i = 0; i < answers.size(); ++i) {
            values.push_back(simulated_value(state, side, answers[i], follows[i], base, samples, play));
        }
    }
    const std::optional<double> stay = values.front();
    if (!stay) return std::nullopt;  // the policy's answer is refused: Bot::decide falls back
    std::optional<RuleChoice> best;
    for (std::size_t i = 0; i < answers.size(); ++i) {
        const GameAction& a = answers[i];
        const std::optional<double>& v = values[i + 1];
        if (!v) continue;
        const double gain = *v - limit_cost(state, a) - *stay;
        if (gain > kChooserMinGain && (!best || gain > best->gain)) {
            char buf[96];
            std::snprintf(buf, sizeof buf, " (+%.3f over %s, %d playouts each; D-156)", gain,
                          std::string(core::action_name(policy)).c_str(), used);
            best = RuleChoice{a, "Chooser: " + answer_label(state, a) + buf, gain};
        }
    }
    return best;
}

}  // namespace wh40k::ai::normal
