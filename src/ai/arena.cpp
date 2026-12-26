#include "arena.hpp"

#include "attach_plan.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <variant>

#include "auto_actions.hpp"
#include "core/data/rules_inventory.hpp"
#include "core/data/datasheet.hpp"
#include "core/data/faction_index.hpp"
#include "core/data/load_error.hpp"
#include "core/data/random_roster.hpp"
#include "core/data/rule_records.hpp"
#include "core/data/scenario_loader.hpp"
#include "core/engine/actions.hpp"
#include "core/engine/move_not_made.hpp"
#include "core/geometry/distance.hpp"
#include "core/geometry/engagement.hpp"
#include "core/geometry/oval.hpp"
#include "core/rules/shooting.hpp"
#include "core/rules/terrain.hpp"
#include "core/serialization/json.hpp"
#include "core/state/objectives.hpp"
#include "core/state/points_destroyed.hpp"
#include "core/state/queries.hpp"
#include "normal/formation_shape.hpp"
#include "session.hpp"
#include "state_hash.hpp"

namespace wh40k::ai {

namespace {

std::size_t reverts_in(const client::LogEntry& entry) {
    // M182b (D-202): a rule's move or a rolled fight move ended "not made" (D-168, D-198) is no revert.
    return static_cast<std::size_t>(std::count_if(entry.events.begin(), entry.events.end(), [](const core::GameEvent& e) {
        const auto* r = std::get_if<core::event::UnitMoveReverted>(&e);
        return r != nullptr && !core::move_not_made(*r);
    }));
}

// Every model's wounds left, by side (a destroyed model is gone, so it counts 0). D-081 (M74): units not yet set up
// count too, so a game that starts with a deployment by hand has its full wounds at the start (nothing changes for any
// other game: they have none).
std::array<int, 2> wounds_left(const core::GameState& state) {
    std::array<int, 2> out{};
    for (const std::vector<core::Unit>* units : {&state.units, &state.undeployed, &state.reserves}) {  // M110: reserves
        for (const core::Unit& u : *units) {
            for (const core::Model& m : u.models) out[core::side_index(u.side)] += m.wounds_remaining;
        }
    }
    for (const core::EmbarkedUnit& e : state.embarked) {  // M111 (D-113): and the embarked units
        for (const core::Model& m : e.unit.models) out[core::side_index(e.unit.side)] += m.wounds_remaining;
    }
    return out;
}

double percentile(std::vector<double> v, double p) {
    if (v.empty()) return 0.0;
    std::sort(v.begin(), v.end());
    const std::size_t i = std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size() - 1) + 0.5));
    return v[i];
}

bool has_id(const std::vector<std::uint32_t>& sorted, std::uint32_t id) {
    return std::binary_search(sorted.begin(), sorted.end(), id);
}

void insert_id(std::vector<std::uint32_t>& sorted, std::uint32_t id) {
    const auto it = std::lower_bound(sorted.begin(), sorted.end(), id);
    if (it == sorted.end() || *it != id) sorted.insert(it, id);
}

bool within_12(const core::Unit& a, const core::Unit& b) {
    const std::optional<float> d = core::unit_distance(a, b);
    return d && core::within(*d, 12.0f * core::MM_PER_INCH);
}

}  // namespace

// ---- M78 (D-083 part 0): teamwork statistics ----

EngagementSnapshot engagement_snapshot(const core::GameState& state) {
    EngagementSnapshot out;
    const std::vector<core::Unit>& units = state.units;
    // engaged[i]: the enemy units unit i is engaged with.
    std::vector<std::vector<core::UnitId>> engaged(units.size());
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (!units[i].models.empty()) engaged[i] = core::engaged_enemy_units(state, units[i]);
    }
    for (std::size_t e = 0; e < units.size(); ++e) {
        const core::Unit& enemy = units[e];
        if (enemy.models.empty()) continue;
        const std::size_t ours = core::side_index(core::opponent(enemy.side));
        int engaging = 0;
        for (std::size_t i = 0; i < units.size(); ++i) {
            if (std::find(engaged[i].begin(), engaged[i].end(), enemy.id) != engaged[i].end()) ++engaging;
        }
        if (engaging >= 2) out.ganged_up[ours].push_back(enemy.id);
    }
    for (std::size_t i = 0; i < units.size(); ++i) {
        const core::Unit& u = units[i];
        const bool lone = std::any_of(engaged[i].begin(), engaged[i].end(), [&](core::UnitId eid) {
            const core::Unit* enemy = state.find_unit(eid);
            if (enemy == nullptr) return false;
            return std::none_of(units.begin(), units.end(), [&](const core::Unit& other) {
                return other.id != u.id && other.side == u.side && !other.models.empty() && within_12(other, *enemy);
            });
        });
        if (lone) out.lone[core::side_index(u.side)].push_back(u.id);
    }
    // M87 (D-086): connected groups of engagements (union-find over the units, a link per engaged pair).
    std::vector<std::size_t> root(units.size());
    for (std::size_t i = 0; i < units.size(); ++i) root[i] = i;
    const auto find = [&](std::size_t i) {
        while (root[i] != i) i = root[i] = root[root[i]];
        return i;
    };
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (!units[i].models.empty()) ++out.on_battlefield;
        for (const core::UnitId eid : engaged[i]) {
            for (std::size_t j = 0; j < units.size(); ++j) {
                if (units[j].id == eid) root[find(i)] = find(j);
            }
        }
    }
    std::vector<int> size(units.size(), 0);
    for (std::size_t i = 0; i < units.size(); ++i) {
        if (!engaged[i].empty()) ++size[find(i)];
    }
    for (const int n : size) out.largest_cluster = std::max(out.largest_cluster, n);
    return out;
}

int distinct_targets(const core::event::ShootingStarted& shoot) {
    std::vector<std::uint32_t> targets;
    for (const core::WeaponSelection& s : shoot.selections) insert_id(targets, s.target.v);
    return static_cast<int>(targets.size());
}

void TeamworkCounter::flush_shooting() {
    for (std::size_t s = 0; s < 2; ++s) {
        int total = 0;
        int top = 0;
        for (const auto& [target, n] : phase_shots_[s]) {
            total += n;
            top = std::max(top, n);
        }
        if (total > 0) {
            ++stats_.shooting_phases[s];
            stats_.top_share_sum[s] += static_cast<double>(top) / static_cast<double>(total);
        }
        phase_shots_[s].clear();
    }
}

void TeamworkCounter::observe_shoot(const core::GameState& before, core::UnitId unit) {
    if (before.terrain.empty()) return;
    const core::Unit* u = before.find_unit(unit);
    if (u == nullptr || u->models.empty()) return;
    const std::size_t s = core::side_index(u->side);
    // The unit's longest range (any model's ranged weapon profile).
    std::optional<float> longest;
    for (const core::Model& m : u->models) {
        for (const core::Weapon& w : m.weapons) {
            for (const core::WeaponProfile& p : w.profiles) {
                if (p.kind == core::WeaponKind::Ranged && p.range_mm) longest = std::max(longest.value_or(0.0f), *p.range_mm);
            }
        }
    }
    if (!longest) return;
    for (const core::Unit& e : before.units) {
        if (e.side == u->side || e.models.empty()) continue;
        // The first model of ours within that range of the enemy unit (D-009, edge to edge).
        const core::Model* in_range = nullptr;
        for (const core::Model& m : u->models) {
            for (const core::Model& t : e.models) {
                if (core::within(core::base_distance(core::pose_of(m), core::pose_of(t)), *longest)) in_range = &m;
                if (in_range != nullptr) break;
            }
            if (in_range != nullptr) break;
        }
        if (in_range == nullptr) continue;
        if (std::any_of(u->models.begin(), u->models.end(),
                        [&](const core::Model& m) { return core::unit_visible_to_model(before, m, e); })) {
            continue;
        }
        const core::VisibilityProblemKind kind = core::visibility_problem(before, *in_range, e).kind;
        if (kind == core::VisibilityProblemKind::Hidden) ++stats_.refused_hidden[s];
        if (kind == core::VisibilityProblemKind::Terrain) ++stats_.refused_terrain[s];
    }
}

void TeamworkCounter::observe(const std::vector<core::GameEvent>& events, const core::GameState& after) {
    for (const core::GameEvent& e : events) {
        if (const auto* p = std::get_if<core::event::PhaseStarted>(&e)) {
            flush_shooting();
            if (p->phase == core::Phase::Fight) {  // the start of a Fight phase: the state after this action
                const EngagementSnapshot snap = engagement_snapshot(after);
                for (std::size_t s = 0; s < 2; ++s) {
                    stats_.gang_ups[s] += static_cast<int>(snap.ganged_up[s].size());
                    stats_.lone_engagements[s] += static_cast<int>(snap.lone[s].size());
                    for (const core::UnitId id : snap.ganged_up[s]) insert_id(ganged_[s], id.v);
                    stats_.ganged_units[s] = static_cast<int>(ganged_[s].size());
                }
                stats_.largest_cluster = std::max(stats_.largest_cluster, snap.largest_cluster);  // M87
                if (snap.on_battlefield > 0) {
                    stats_.largest_cluster_share =
                        std::max(stats_.largest_cluster_share, static_cast<double>(snap.largest_cluster) /
                                                                   static_cast<double>(snap.on_battlefield));
                }
            }
        } else if (std::holds_alternative<core::event::PhaseEnded>(e)) {
            flush_shooting();
        } else if (std::holds_alternative<core::event::TurnStarted>(e)) {  // M156: a new turn, nobody has acted
            acted_.clear();
        } else if (const auto* f = std::get_if<core::event::UnitSelectedToFight>(&e)) {
            insert_id(acted_, f->unit.v);
        } else if (const auto* te = std::get_if<core::event::TurnEnded>(&e)) {  // M156: idle unit-turns
            count_idle(after, te->side);
        } else if (const auto* vp = std::get_if<core::event::VictoryPointsScored>(&e)) {  // M87 (D-086)
            if (stats_.area_vp.size() <= vp->objective) stats_.area_vp.resize(vp->objective + 1, std::array<int, 2>{});
            stats_.area_vp[vp->objective][core::side_index(vp->side)] += vp->vp;
        } else if (const auto* sh = std::get_if<core::event::ShootingStarted>(&e)) {
            const core::Unit* u = after.find_unit(sh->unit);
            if (u == nullptr) continue;
            const std::size_t s = core::side_index(u->side);
            insert_id(acted_, sh->unit.v);  // M156
            ++stats_.shoots[s];
            stats_.shoot_targets[s] += distinct_targets(*sh);
            if (!after.terrain.empty()) {  // M88 (D-089)
                for (const core::WeaponSelection& sel : sh->selections) {
                    ++stats_.ranged_selections[s];
                    if (sel.benefit_of_cover) ++stats_.covered_selections[s];
                }
            }
            for (const core::WeaponSelection& sel : sh->selections) {
                auto& shots = phase_shots_[s];
                const auto it = std::find_if(shots.begin(), shots.end(),
                                             [&](const std::pair<std::uint32_t, int>& t) { return t.first == sel.target.v; });
                if (it == shots.end()) {
                    shots.emplace_back(sel.target.v, 1);
                } else {
                    ++it->second;
                }
            }
        }
    }
    // Contact, after every action.
    for (const core::Unit& u : after.units) {
        if (u.models.empty()) continue;
        const std::size_t s = core::side_index(u.side);
        if (!has_id(seen_, u.id.v)) {
            insert_id(seen_, u.id.v);
            ++stats_.units[s];
            ++stats_.never_within_12[s];
        }
        if (!has_id(contacted_, u.id.v)) {
            const bool close = std::any_of(after.units.begin(), after.units.end(), [&](const core::Unit& e) {
                return e.side != u.side && !e.models.empty() && within_12(u, e);
            });
            if (close) {
                insert_id(contacted_, u.id.v);
                --stats_.never_within_12[s];
            }
        }
        if (stats_.first_engagement_round[s] == 0 && core::is_engaged(after, u)) {
            stats_.first_engagement_round[s] = std::max(1, after.flow.battle_round);
        }
    }
}

void TeamworkCounter::count_idle(const core::GameState& after, core::Side side) {
    const std::size_t s = core::side_index(side);
    for (const core::Unit& u : after.units) {
        if (u.side != side || u.models.empty()) continue;
        ++stats_.unit_turns[s];
        if (has_id(acted_, u.id.v)) continue;
        const bool near_enemy = std::any_of(after.units.begin(), after.units.end(), [&](const core::Unit& e) {
            return e.side != side && !e.models.empty() && within_12(u, e);
        });
        if (near_enemy || !core::objectives_within(after, u, 12.0f).empty()) continue;
        ++stats_.idle_unit_turns[s];
    }
    count_lines(after, side);
}

// D-194: the units of `side` standing in a line at the end of its turn.
void TeamworkCounter::count_lines(const core::GameState& after, core::Side side) {
    const std::size_t s = core::side_index(side);
    for (const core::Unit& u : after.units) {
        if (u.side != side || u.models.size() < normal::kShapeMinModels) continue;
        const core::Unit* closest = nullptr;
        float best = 0.0f;
        bool engaged = false;
        for (const core::Unit& e : after.units) {
            if (e.side == side || e.models.empty()) continue;
            const std::optional<float> od = core::unit_distance(u, e);
            if (!od) continue;
            const float d = *od;
            if (core::within(d, core::kEngagementRangeMm)) engaged = true;
            if (closest == nullptr || d < best) {
                closest = &e;
                best = d;
            }
        }
        if (closest == nullptr || engaged) continue;
        std::vector<core::Position> ps;
        std::vector<core::Base> bases;
        for (const core::Model& m : u.models) {
            ps.push_back(m.position);
            bases.push_back(m.base);
        }
        core::Position c{0.0f, 0.0f, 0.0f};
        for (const core::Model& m : closest->models) {
            c.x += m.position.x / static_cast<float>(closest->models.size());
            c.y += m.position.y / static_cast<float>(closest->models.size());
        }
        ++stats_.shaped_unit_turns[s];
        if (normal::line_share(ps, bases, c) >= 0.75) ++stats_.line_unit_turns[s];
    }
}

TeamworkStats TeamworkCounter::stats() const {
    TeamworkCounter copy = *this;
    copy.flush_shooting();
    return copy.stats_;
}

GameRecord play_bot_game(const core::GameState& scenario, std::uint64_t seed, BotConfig a, BotConfig b,
                         std::size_t step_cap, std::vector<double>* decision_ms, std::vector<std::string>* trace,
                         std::vector<core::Side>* decision_sides) {
    // D-096 (M95): a bot that plays no stratagem never sees a window: its session declines them.
    client::GameSession session =
        client::GameSession::new_game(scenario, seed, {true, true}, {!a.plays_stratagems(), !b.plays_stratagems()});
    return play_bot_session(session, a, b, step_cap, decision_ms, trace, decision_sides);
}

GameRecord play_bot_session(client::GameSession& session, BotConfig a, BotConfig b, std::size_t step_cap,
                            std::vector<double>* decision_ms, std::vector<std::string>* trace,
                            std::vector<core::Side>* decision_sides) {
    GameRecord rec;
    rec.seed = session.seed();
    session.set_auto_decline(core::Side::A, !a.plays_stratagems());  // D-096: from now on (play_bot_game sets it at once)
    session.set_auto_decline(core::Side::B, !b.plays_stratagems());
    session.set_declined_stratagems(core::Side::A, a.declined_stratagems());  // D-097: the windows it can't use
    session.set_declined_stratagems(core::Side::B, b.declined_stratagems());
    // D-108 (M106): a bot that makes no scout move (its key at 0, or its side taking the second turn) never sees the
    // pre-battle step: its session skips each for it (from the start too: a scenario with formations meets the step as
    // the game starts).
    const core::Side first_turn = session.state().first_turn;
    session.set_auto_skip_scouts(core::Side::A, !a.plays_scouts(core::Side::A, first_turn));
    session.set_auto_skip_scouts(core::Side::B, !b.plays_scouts(core::Side::B, first_turn));
    (void)session.roll_automatically();
    const std::array<int, 2> wounds_at_start = wounds_left(session.state());
    std::array<Bot, 2> bots{Bot(a), Bot(b)};
    // As the client runs a bot game: skip steps with nothing to do, never auto-allocate for a bot (D-054).
    client::AutoSettings autos;
    autos.skip_empty_steps = true;
    autos.auto_allocate = false;
    autos.bot_controlled = {true, true};
    std::size_t logged = 0;
    TeamworkCounter teamwork;  // M78 (D-083 part 0)
    teamwork.observe({}, session.state());
    std::optional<core::UnitId> objective_mover;  // M90: the unit of the Objective Consolidation in progress
    // After every accepted action (so the state is the one right after it, for M78's statistics).
    const auto count_new = [&] {
        for (; logged < session.log().size(); ++logged) {
            const client::LogEntry& entry = session.log()[logged];
            teamwork.observe(entry.events, session.state());
            rec.reverted += reverts_in(entry);
            for (const core::GameEvent& e : entry.events) {
                if (const auto* r = std::get_if<core::event::ModelRemovedForCoherency>(&e)) {
                    if (const core::Unit* u = session.state().find_unit(r->unit)) ++rec.coherency_removed[core::side_index(u->side)];
                }
                if (const auto* s = std::get_if<core::event::ConsolidationStarted>(&e)) {
                    objective_mover = s->objective ? std::optional<core::UnitId>(s->unit) : std::nullopt;
                }
                if (const auto* c = std::get_if<core::event::UnitMoveCommitted>(&e)) {
                    const bool fight_move =
                        c->move_type == core::MoveType::PileIn || c->move_type == core::MoveType::Consolidation;
                    const core::Unit* u = session.state().find_unit(c->unit);
                    if (fight_move && u != nullptr) ++rec.fight_moves[core::side_index(u->side)];
                    if (c->move_type == core::MoveType::Consolidation && objective_mover == c->unit && u != nullptr) {
                        ++rec.objective_consolidations[core::side_index(u->side)];  // M90 (D-091)
                    }
                    // M91 (D-092): a charge move that ends with a model within range of an objective.
                    if (c->move_type == core::MoveType::Charge && u != nullptr && session.state().mission) {
                        const auto& areas = session.state().mission->objectives;
                        const bool onto = std::any_of(areas.begin(), areas.end(), [&](const core::ObjectiveArea& area) {
                            return std::any_of(u->models.begin(), u->models.end(), [&](const core::Model& m) {
                                return core::model_within_objective(m, area);
                            });
                        });
                        if (onto) ++rec.charges_onto_areas[core::side_index(u->side)];
                    }
                }
            }
        }
    };
    while (session.pending() && session.history().size() < step_cap) {
        // M78: each automatic action counted as it is taken (the default submit, then the count).
        (void)client::run_auto_actions(session, autos, [&](const core::GameAction& action) {
            const bool ok = session.submit(action).ok();
            count_new();
            return ok;
        });
        count_new();
        if (!session.pending()) break;
        const core::Side side = session.pending()->side;
        if (std::holds_alternative<core::decision::PileIn>(session.pending()->kind) ||
            std::holds_alternative<core::decision::Consolidate>(session.pending()->kind)) {
            ++rec.fight_move_steps[core::side_index(side)];
        }
        const auto t0 = std::chrono::steady_clock::now();
        const BotChoice choice = bots[core::side_index(side)].decide(session.state(), side);
        const auto t1 = std::chrono::steady_clock::now();
        if (decision_ms != nullptr) decision_ms->push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
        if (decision_sides != nullptr) decision_sides->push_back(side);
        if (trace != nullptr) {
            trace->push_back("R" + std::to_string(session.state().flow.battle_round) + " " +
                             (side == core::Side::A ? "A " : "B ") + std::string(core::action_name(choice.action)) +
                             ": " + choice.reason);
        }
        if (choice.stopped) {
            rec.problems = choice.problems;
            rec.problems.insert(rec.problems.begin(), "the bot stopped: " + choice.reason);
            break;
        }
        if (const auto* shoot = std::get_if<core::action::Shoot>(&choice.action)) {
            teamwork.observe_shoot(session.state(), shoot->unit);  // M88: before the targets are shot
        } else if (std::holds_alternative<core::action::EndShootStep>(choice.action) && !session.state().terrain.empty()) {
            // M91 (D-092): the units that could still shoot, every model hidden (13.09), when the bot ends the step.
            core::TerrainView view(session.state());
            std::vector<std::uint32_t> seen;
            for (const core::GameAction& legal : session.legal()) {
                const auto* t = std::get_if<core::action::Shoot>(&legal);
                if (t == nullptr || std::find(seen.begin(), seen.end(), t->unit.v) != seen.end()) continue;
                seen.push_back(t->unit.v);
                const core::Unit* u = session.state().find_unit(t->unit);
                if (u == nullptr || u->models.empty()) continue;
                if (std::all_of(u->models.begin(), u->models.end(),
                                [&](const core::Model& m) { return view.hidden(*u, m); })) {
                    ++rec.holds_of_fire[core::side_index(u->side)];
                }
            }
        }
        const core::ValidationResult r = session.submit(choice.action);
        if (!r.ok()) {
            ++rec.rejected;
            rec.problems.push_back("rejected " + std::string(core::action_name(choice.action)) + ": " + r.reasons.front());
            break;
        }
        count_new();
    }
    const core::GameState& end = session.state();
    rec.steps = session.history().size();
    rec.finished = end.result.has_value();
    if (end.result) rec.winner = end.result->winner;
    rec.on_points = end.result && end.result->points.has_value();  // M67 (D-076)
    if (end.result && end.result->vp) {  // M86 (D-084): VP first; points destroyed only settle equal VP
        rec.on_vp = end.result->vp->total[0] != end.result->vp->total[1];
        rec.on_points = !rec.on_vp;
    }
    if (end.mission) {  // M86 (D-084): both sides' VP by the end
        const core::VpTally vp = core::vp_tally(end);
        rec.objective_vp = vp.objectives;
        rec.kill_vp = vp.kills;
        rec.total_vp = vp.total;
    }
    if (end.result_rule == core::ResultRule::PointsDestroyed || end.result_rule == core::ResultRule::Mission) {  // M68 (D-077): the points destroyed by the end
        const core::PointsTally tally = core::points_destroyed(end);
        for (std::size_t i = 0; i < 2; ++i) {
            rec.points_destroyed[i] = static_cast<double>(tally.destroyed[i]) / static_cast<double>(tally.denominator);
        }
    }
    if (!rec.finished && rec.problems.empty()) rec.problems.push_back("step cap reached");
    rec.end_round = end.flow.battle_round;
    for (const core::Unit& u : end.units) rec.surviving_models[core::side_index(u.side)] += static_cast<int>(u.models.size());
    const std::array<int, 2> wounds_at_end = wounds_left(end);
    for (std::size_t i = 0; i < 2; ++i) rec.wounds_lost[i] = wounds_at_start[i] - wounds_at_end[i];
    rec.fallbacks = bots[0].fallbacks() + bots[1].fallbacks();
    rec.teamwork = teamwork.stats();
    return rec;
}

ArenaResult run_arena(const core::GameState& scenario, int games, std::uint64_t first_seed, BotConfig a, BotConfig b,
                      std::size_t step_cap) {
    return run_arena([&scenario](std::uint64_t) { return scenario; }, games, first_seed, a, b, step_cap);
}

ArenaResult run_arena(const ScenarioForSeed& scenario_for, int games, std::uint64_t first_seed, BotConfig a,
                      BotConfig b, std::size_t step_cap) {
    ArenaResult r;
    std::vector<double> ms;
    std::vector<core::Side> sides;
    for (int i = 0; i < games; ++i) {
        const std::uint64_t seed = first_seed + static_cast<std::uint64_t>(i);
        r.games.push_back(play_bot_game(scenario_for(seed), seed, a, b, step_cap, &ms, nullptr, &sides));
    }
    for (const GameRecord& g : r.games) {
        if (!g.finished) {
            ++r.unfinished;
        } else if (g.winner) {
            ++r.wins[core::side_index(*g.winner)];
            if (g.on_points) ++r.points_wins[core::side_index(*g.winner)];  // M67 (D-076)
            if (g.on_vp) ++r.vp_wins[core::side_index(*g.winner)];          // M86 (D-084)
        } else {
            ++r.draws;
            if (g.on_points) ++r.points_draws;
        }
        r.rejected += g.rejected;
        r.reverted += g.reverted;
        r.mean_end_round += g.end_round;
        r.mean_surviving[0] += g.surviving_models[0];
        r.mean_surviving[1] += g.surviving_models[1];
        r.mean_wounds_lost[0] += g.wounds_lost[0];
        r.mean_wounds_lost[1] += g.wounds_lost[1];
        r.fallbacks += g.fallbacks;
        r.coherency_removed[0] += g.coherency_removed[0];
        r.coherency_removed[1] += g.coherency_removed[1];
        for (std::size_t s = 0; s < 2; ++s) {
            r.fight_move_steps[s] += g.fight_move_steps[s];
            r.fight_moves[s] += g.fight_moves[s];
            r.objective_consolidations[s] += g.objective_consolidations[s];  // M90
            r.holds_of_fire[s] += g.holds_of_fire[s];                      // M91
            r.charges_onto_areas[s] += g.charges_onto_areas[s];
            r.mean_points_destroyed[s] += g.points_destroyed[s];
            r.mean_objective_vp[s] += g.objective_vp[s];  // M86
            r.mean_kill_vp[s] += g.kill_vp[s];
            const TeamworkStats& t = g.teamwork;  // M78
            r.teamwork.gang_ups[s] += t.gang_ups[s];
            r.teamwork.ganged_units[s] += t.ganged_units[s];
            r.teamwork.lone_engagements[s] += t.lone_engagements[s];
            r.teamwork.shoots[s] += t.shoots[s];
            r.teamwork.shoot_targets[s] += t.shoot_targets[s];
            r.teamwork.shooting_phases[s] += t.shooting_phases[s];
            r.teamwork.top_share_sum[s] += t.top_share_sum[s];
            r.teamwork.units[s] += t.units[s];
            r.teamwork.never_within_12[s] += t.never_within_12[s];
            r.teamwork.first_engagement_round[s] += t.first_engagement_round[s];
            if (t.first_engagement_round[s] > 0) ++r.engaged_games[s];
            r.teamwork.ranged_selections[s] += t.ranged_selections[s];  // M88
            r.teamwork.covered_selections[s] += t.covered_selections[s];
            r.teamwork.refused_hidden[s] += t.refused_hidden[s];
            r.teamwork.refused_terrain[s] += t.refused_terrain[s];
            r.teamwork.unit_turns[s] += t.unit_turns[s];  // M156
            r.teamwork.idle_unit_turns[s] += t.idle_unit_turns[s];
            r.teamwork.shaped_unit_turns[s] += t.shaped_unit_turns[s];  // D-194
            r.teamwork.line_unit_turns[s] += t.line_unit_turns[s];
        }
        // M87 (D-086)
        r.teamwork.largest_cluster += g.teamwork.largest_cluster;
        r.teamwork.largest_cluster_share += g.teamwork.largest_cluster_share;
        if (r.teamwork.area_vp.size() < g.teamwork.area_vp.size()) {
            r.teamwork.area_vp.resize(g.teamwork.area_vp.size(), std::array<int, 2>{});
        }
        for (std::size_t i = 0; i < g.teamwork.area_vp.size(); ++i) {
            for (std::size_t s = 0; s < 2; ++s) r.teamwork.area_vp[i][s] += g.teamwork.area_vp[i][s];
        }
    }
    if (!r.games.empty()) {
        const double n = static_cast<double>(r.games.size());
        r.mean_end_round /= n;
        r.mean_surviving[0] /= n;
        r.mean_surviving[1] /= n;
        r.mean_wounds_lost[0] /= n;
        r.mean_wounds_lost[1] /= n;
        r.mean_points_destroyed[0] /= n;
        r.mean_points_destroyed[1] /= n;
        for (std::size_t s = 0; s < 2; ++s) {
            r.mean_objective_vp[s] /= n;
            r.mean_kill_vp[s] /= n;
        }
    }
    r.p50_ms = percentile(ms, 0.50);
    r.p95_ms = percentile(ms, 0.95);
    r.max_ms = ms.empty() ? 0.0 : *std::max_element(ms.begin(), ms.end());
    for (std::size_t s = 0; s < 2; ++s) {  // M68: each side's bot alone
        std::vector<double> own;
        for (std::size_t i = 0; i < ms.size() && i < sides.size(); ++i) {
            if (core::side_index(sides[i]) == s) own.push_back(ms[i]);
        }
        r.side_p50_ms[s] = percentile(own, 0.50);
        r.side_p95_ms[s] = percentile(own, 0.95);
        r.side_max_ms[s] = own.empty() ? 0.0 : *std::max_element(own.begin(), own.end());
    }
    return r;
}

PerGameReport run_per_game(const core::GameState& scenario, int games, std::uint64_t first_seed, BotConfig a,
                           BotConfig b, std::size_t step_cap) {
    return run_per_game([&scenario](std::uint64_t) { return scenario; }, games, first_seed, a, b, step_cap);
}

PerGameReport run_per_game(const ScenarioForSeed& scenario_for, int games, std::uint64_t first_seed, BotConfig a,
                           BotConfig b, std::size_t step_cap) {
    const auto hash_text = [](const std::string& text) {
        Fnv1a h;
        h.bytes(text.data(), text.size());
        return static_cast<unsigned long long>(h.value());
    };
    PerGameReport out;
    std::vector<double> ms;
    char buf[1024];
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < games; ++i) {
        const std::uint64_t s = first_seed + static_cast<std::uint64_t>(i);
        client::GameSession session =
            client::GameSession::new_game(scenario_for(s), s, {true, true}, {!a.plays_stratagems(), !b.plays_stratagems()});
        std::vector<std::string> lines;
        const GameRecord g = play_bot_session(session, a, b, step_cap, &ms, &lines);
        std::string trace;
        for (const std::string& l : lines) trace += l + "\n";
        std::snprintf(buf, sizeof buf,
                      "game %llu: finished %d winner %s round %d steps %zu surviving %d/%d wounds lost %d/%d coherency "
                      "%d/%d fight steps %d/%d fight moves %d/%d rejected %zu reverted %zu fallbacks %zu "
                      "actions %016llx state %016llx trace %016llx idle %d/%d vp %d/%d\n",
                      static_cast<unsigned long long>(s), g.finished ? 1 : 0,
                      g.winner ? (*g.winner == core::Side::A ? "A" : "B") : "none", g.end_round, g.steps,
                      g.surviving_models[0], g.surviving_models[1], g.wounds_lost[0], g.wounds_lost[1],
                      g.coherency_removed[0], g.coherency_removed[1], g.fight_move_steps[0], g.fight_move_steps[1],
                      g.fight_moves[0], g.fight_moves[1], g.rejected, g.reverted, g.fallbacks,
                      hash_text(nlohmann::json(session.history()).dump()),
                      hash_text(nlohmann::json(session.state()).dump()), hash_text(trace),
                      g.teamwork.idle_unit_turns[0], g.teamwork.idle_unit_turns[1],  // M156
                      g.total_vp[0], g.total_vp[1]);  // D-182
        out.text += buf;
        out.clean = out.clean && g.finished && g.rejected == 0 && g.reverted == 0;
    }
    const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double max_ms = ms.empty() ? 0.0 : *std::max_element(ms.begin(), ms.end());
    std::snprintf(buf, sizeof buf, "decisions %zu: p50 %.3f ms, p95 %.3f ms, max %.3f ms; wall %.2f s\n", ms.size(),
                  percentile(ms, 0.50), percentile(ms, 0.95), max_ms, wall);
    out.text += buf;
    return out;
}

ArmySource load_army_source(const std::filesystem::path& repo_root) {
    return ArmySource{core::load_factions(repo_root), core::caching_datasheet_resolver(repo_root), std::nullopt,
                      std::nullopt};
}

core::GameState custom_battle_state(const ArmySource& source, const core::ArmyList& a_list, const core::ArmyList& b_list,
                                    core::Side first_turn, core::DeploymentMode mode, std::array<bool, 2> attach,
                                    std::array<bool, 2> reserves) {
    // M107 (D-109): a bot side's Muster Armies step; M110 (D-112): then its Declare Battle Formations choice (20.01).
    const auto mustered = [&source](const core::ArmyList& list, bool on, bool to_reserves) {
        const core::Faction* f = core::find_faction(source.factions, list.faction);
        if (f == nullptr) return list;
        // M114 (D-116): 23.01: its AIRCRAFT units into strategic reserves first (rules knowledge, no key).
        const core::ArmyList aircraft = place_aircraft(list, source.resolve);
        core::ArmyList out = on ? attach_leaders(aircraft, *f, source.resolve) : aircraft;
        return to_reserves ? place_reserves(out, *f, source.resolve) : out;
    };
    const core::ArmyList a = mustered(a_list, attach[0], reserves[0]);
    const core::ArmyList b = mustered(b_list, attach[1], reserves[1]);
    nlohmann::json scenario = core::custom_battle_scenario(a, b, first_turn, source.factions, source.resolve, mode,
                                                           source.mission ? &*source.mission : nullptr,
                                                           source.terrain ? &*source.terrain : nullptr);
    if (source.army_rules) core::add_army_rules(scenario, a, b, source.factions, source.resolve);  // M145 (D-147)
    return core::build_game_state(scenario, source.resolve);
}

core::GameState mission_pack_battle_state(const ArmySource& source, const std::filesystem::path& repo_root,
                                          const core::ArmyList& a_list, const core::ArmyList& b_list,
                                          const core::MissionPackChoice& pack, std::array<bool, 2> attach,
                                          std::array<bool, 2> reserves) {
    const auto mustered = [&source](const core::ArmyList& list, bool on, bool to_reserves) {
        const core::Faction* f = core::find_faction(source.factions, list.faction);
        if (f == nullptr) return list;
        const core::ArmyList aircraft = place_aircraft(list, source.resolve);  // 23.01
        core::ArmyList out = on ? attach_leaders(aircraft, *f, source.resolve) : aircraft;
        return to_reserves ? place_reserves(out, *f, source.resolve) : out;
    };
    const core::ArmyList a = mustered(a_list, attach[0], reserves[0]);
    const core::ArmyList b = mustered(b_list, attach[1], reserves[1]);
    nlohmann::json scenario = core::mission_pack_battle_scenario(a, b, source.factions, source.resolve, pack);
    if (source.army_rules) core::add_army_rules(scenario, a, b, source.factions, source.resolve);  // M145 (D-147)
    return core::build_game_state(scenario, source.resolve, [repo_root](const std::string& file) {
        return core::read_json_file(repo_root / file);
    });
}

core::MissionPackChoice matrix_choice(const core::MissionMatrix& matrix, std::size_t n) {
    const std::size_t pairing = n % 25;
    core::MissionPackChoice pack;
    pack.dispositions = {core::kForceDispositions[pairing / 5], core::kForceDispositions[pairing % 5]};
    const std::vector<std::string>* layouts = core::matchup_layouts(matrix, pack.dispositions[0], pack.dispositions[1]);
    if (layouts == nullptr || layouts->empty()) {
        throw core::DataError("D-136: the matrix lists no layout for a pairing of force dispositions");
    }
    pack.layout = (*layouts)[(n / 25) % layouts->size()];
    return pack;
}

core::ArmyList pack_stock_list(core::ArmyList list, bool army_rules, bool& free) {
    free = army_rules && list.roster.has_value();
    if (free) {
        list.roster->disposition.reset();  // D-163: the pairing's disposition overrides the roster's (answer 11)
    } else {
        list.roster.reset();  // M139 (D-141): format 1, a free disposition
    }
    return list;
}

core::GameState random_armies_battle(const ArmySource& source, std::uint64_t seed, core::Side first_turn,
                                     core::DeploymentMode mode, std::array<bool, 2> attach, std::array<bool, 2> reserves,
                                     core::BattleSize size) {
    const core::Faction* csm = core::find_faction(source.factions, "chaos_space_marines");
    const core::Faction* tyranids = core::find_faction(source.factions, "tyranids");
    if (csm == nullptr || tyranids == nullptr) {
        throw core::DataError("D-079: --random-armies needs the factions 'chaos_space_marines' and 'tyranids'");
    }
    return custom_battle_state(source,
                               core::random_army(*csm, source.resolve, core::random_army_seed(core::Side::A, seed), size),
                               core::random_army(*tyranids, source.resolve, core::random_army_seed(core::Side::B, seed), size),
                               first_turn, mode, attach, reserves);
}

std::vector<std::string> add_catalogue_factions(ArmySource& source, const std::filesystem::path& repo_root) {
    std::vector<std::string> ids;
    std::shared_ptr<const core::RuleRecords> records;  // read once for every faction (D-291)
    for (const core::FactionIndexEntry& e : core::faction_index(repo_root, source.factions)) {
        ids.push_back(e.id);
        if (core::find_faction(source.factions, e.id) == nullptr) {
            if (!records) records = core::shared_rule_records(repo_root);
            source.factions.push_back(core::catalogue_faction(repo_root, e, records));
        }
    }
    return ids;
}

std::string roster_faction_for(const ArmySource& source, const std::vector<std::string>& ids, const std::string& wanted,
                               core::Side side, std::uint64_t seed, const std::string& avoid,
                               std::optional<core::BattleSize> size) {
    if (wanted != "any") return wanted;
    std::vector<std::string> musterable;
    for (const std::string& id : ids) {
        const core::Faction* f = core::find_faction(source.factions, id);
        if (f != nullptr && id != avoid && !core::undrawable_reason(*f, source.resolve, size)) musterable.push_back(id);
    }
    if (musterable.empty()) throw core::DataError("D-144: no musterable faction for a random roster");
    // SplitMix64's finaliser on the side's roster seed: a faction per game and side.
    std::uint64_t z = core::random_army_seed(side, seed) + 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    z ^= z >> 31;
    return musterable[static_cast<std::size_t>(z % musterable.size())];
}

namespace {

std::array<core::ArmyList, 2> random_roster_pair(const ArmySource& source, const std::vector<std::string>& ids,
                                                 const std::array<std::string, 2>& factions, std::uint64_t seed,
                                                 core::BattleSize size) {
    const std::string fa = roster_faction_for(source, ids, factions[0], core::Side::A, seed,
                                              factions[1] == "any" ? std::string() : factions[1], size);
    const std::string fb = roster_faction_for(source, ids, factions[1], core::Side::B, seed, fa, size);
    const core::Faction* a = core::find_faction(source.factions, fa);
    const core::Faction* b = core::find_faction(source.factions, fb);
    if (a == nullptr || b == nullptr) throw core::DataError("D-144: unknown faction '" + (a == nullptr ? fa : fb) + "'");
    return {core::random_roster_army(*a, source.resolve, core::random_army_seed(core::Side::A, seed), size),
            core::random_roster_army(*b, source.resolve, core::random_army_seed(core::Side::B, seed), size)};
}

}  // namespace

core::GameState random_rosters_battle(const ArmySource& source, const std::vector<std::string>& ids,
                                      const std::array<std::string, 2>& factions, std::uint64_t seed,
                                      core::Side first_turn, core::DeploymentMode mode, std::array<bool, 2> attach,
                                      std::array<bool, 2> reserves, core::BattleSize size) {
    const std::array<core::ArmyList, 2> lists = random_roster_pair(source, ids, factions, seed, size);
    return custom_battle_state(source, lists[0], lists[1], first_turn, mode, attach, reserves);
}

core::MissionPackChoice roster_pack_choice(const core::MissionMatrix& matrix, const core::ArmyList& a,
                                           const core::ArmyList& b, int layout, std::uint64_t seed) {
    core::MissionPackChoice pack;
    for (const core::ArmyList* l : {&a, &b}) {
        if (!l->roster || !l->roster->disposition) {
            throw core::DataError("D-144: a random roster records its force disposition (the Companion's step 1)");
        }
    }
    pack.dispositions = {*a.roster->disposition, *b.roster->disposition};
    const std::vector<std::string>* layouts = core::matchup_layouts(matrix, pack.dispositions[0], pack.dispositions[1]);
    if (layouts == nullptr || layouts->empty()) {
        throw core::DataError("D-136: the matrix lists no layout for a pairing of force dispositions");
    }
    const std::size_t k = layout > 0 ? static_cast<std::size_t>(layout - 1) : static_cast<std::size_t>(seed % 3);
    pack.layout = (*layouts)[k % layouts->size()];
    return pack;
}

core::GameState random_rosters_pack_battle(const ArmySource& source, const std::filesystem::path& repo_root,
                                           const core::MissionMatrix& matrix, const std::vector<std::string>& ids,
                                           const std::array<std::string, 2>& factions, std::uint64_t seed, int layout,
                                           std::array<bool, 2> attach, std::array<bool, 2> reserves,
                                           core::BattleSize size) {
    const std::array<core::ArmyList, 2> lists = random_roster_pair(source, ids, factions, seed, size);
    return mission_pack_battle_state(source, repo_root, lists[0], lists[1],
                                     roster_pack_choice(matrix, lists[0], lists[1], layout, seed), attach, reserves);
}

std::string format_arena(const ArenaResult& r, const core::GameState& scenario) {
    char buf[1024];
    const std::string a = scenario.sides[0].name;
    const std::string b = scenario.sides[1].name;
    std::snprintf(buf, sizeof buf,
                  "games %zu: side A (%s) wins %d, side B (%s) wins %d, draws %d, unfinished %d\n"
                  "mean end round %.2f; mean surviving models: A %.2f, B %.2f\n"
                  "mean wounds lost: A %.2f, B %.2f; models removed for coherency: A %d, B %d\n"
                  "rejected actions %zu, UnitMoveReverted %zu, fallbacks %zu\n"
                  "decision time p50 %.3f ms, p95 %.3f ms, max %.3f ms\n"
                  "mean result per game (win +1, draw 0, loss -1): A %+.3f, B %+.3f\n",
                  r.games.size(), a.c_str(), r.wins[0], b.c_str(), r.wins[1], r.draws, r.unfinished, r.mean_end_round,
                  r.mean_surviving[0], r.mean_surviving[1], r.mean_wounds_lost[0], r.mean_wounds_lost[1],
                  r.coherency_removed[0], r.coherency_removed[1], r.rejected,
                  r.reverted, r.fallbacks, r.p50_ms, r.p95_ms, r.max_ms, r.mean_result(core::Side::A),
                  r.mean_result(core::Side::B));
    std::string out = buf;
    std::snprintf(buf, sizeof buf,
                  "decision time by side (M68): A p50 %.3f ms, p95 %.3f ms, max %.3f ms; B p50 %.3f ms, p95 %.3f ms, "
                  "max %.3f ms\n",
                  r.side_p50_ms[0], r.side_p95_ms[0], r.side_max_ms[0], r.side_p50_ms[1], r.side_p95_ms[1],
                  r.side_max_ms[1]);
    out += buf;
    if (scenario.result_rule == core::ResultRule::Mission) {  // M86 (D-084): only for a mission scenario
        std::snprintf(buf, sizeof buf,
                      "decided after the last battle round (D-084): on victory points A wins %d, B wins %d; on points "
                      "destroyed (equal VP) A wins %d, B wins %d; draws %d\n",
                      r.vp_wins[0], r.vp_wins[1], r.points_wins[0], r.points_wins[1], r.points_draws);
        out += buf;
        std::snprintf(buf, sizeof buf,
                      "mean VP by the end (D-084): objectives A %.2f, B %.2f; kills A %.2f, B %.2f; total A %.2f, B "
                      "%.2f\n",
                      r.mean_objective_vp[0], r.mean_objective_vp[1], r.mean_kill_vp[0], r.mean_kill_vp[1],
                      r.mean_objective_vp[0] + r.mean_kill_vp[0], r.mean_objective_vp[1] + r.mean_kill_vp[1]);
        out += buf;
        std::snprintf(buf, sizeof buf, "mean points destroyed by the end (D-077): A %.2f, B %.2f\n",
                      r.mean_points_destroyed[0], r.mean_points_destroyed[1]);
        out += buf;
        if (scenario.mission) {  // M87 (D-086): the mean VP each side scored at each area
            const double n = r.games.empty() ? 1.0 : static_cast<double>(r.games.size());
            std::string areas;
            for (std::size_t i = 0; i < scenario.mission->objectives.size(); ++i) {
                const int va = i < r.teamwork.area_vp.size() ? r.teamwork.area_vp[i][0] : 0;
                const int vb = i < r.teamwork.area_vp.size() ? r.teamwork.area_vp[i][1] : 0;
                std::snprintf(buf, sizeof buf, "%s%s A %.2f / B %.2f", areas.empty() ? "" : "; ",
                              scenario.mission->objectives[i].name.c_str(), va / n, vb / n);
                areas += buf;
            }
            out += "mean objective VP by area (M87): " + areas + "\n";
        }
        {  // M90 (D-091): 12.08 Objective Consolidations committed, per game
            const double n = r.games.empty() ? 1.0 : static_cast<double>(r.games.size());
            std::snprintf(buf, sizeof buf, "objective consolidations a game (M90): A %.2f, B %.2f\n",
                          r.objective_consolidations[0] / n, r.objective_consolidations[1] / n);
            out += buf;
            std::snprintf(buf, sizeof buf, "charges onto an objective a game (M91): A %.2f, B %.2f\n",
                          r.charges_onto_areas[0] / n, r.charges_onto_areas[1] / n);
            out += buf;
        }
    }
    if (scenario.result_rule == core::ResultRule::PointsDestroyed) {  // M67 (D-076): only for such a scenario
        std::snprintf(buf, sizeof buf,
                      "decided on points destroyed after the last battle round (D-076): A wins %d, B wins %d, draws %d\n",
                      r.points_wins[0], r.points_wins[1], r.points_draws);
        out += buf;
        std::snprintf(buf, sizeof buf, "mean points destroyed by the end (D-077): A %.2f, B %.2f\n",
                      r.mean_points_destroyed[0], r.mean_points_destroyed[1]);
        out += buf;
    }
    std::snprintf(buf, sizeof buf,
                  "pile-in / consolidate steps answered: A %d, B %d; pile-ins and consolidations made: A %d, B %d\n",
                  r.fight_move_steps[0], r.fight_move_steps[1], r.fight_moves[0], r.fight_moves[1]);
    out += buf;
    {  // M78 (D-083 part 0): teamwork, per game
        const TeamworkStats& t = r.teamwork;
        const double n = r.games.empty() ? 1.0 : static_cast<double>(r.games.size());
        const auto ratio = [](double x, int d) { return d > 0 ? x / static_cast<double>(d) : 0.0; };
        std::snprintf(buf, sizeof buf,
                      "teamwork (M78), per game: gang-ups A %.2f / B %.2f (distinct enemy units A %.2f / B %.2f); lone "
                      "engagements A %.2f / B %.2f\n",
                      t.gang_ups[0] / n, t.gang_ups[1] / n, t.ganged_units[0] / n, t.ganged_units[1] / n,
                      t.lone_engagements[0] / n, t.lone_engagements[1] / n);
        out += buf;
        std::snprintf(buf, sizeof buf,
                      "shooting spread (M78): distinct targets per shoot A %.3f / B %.3f; top-target share of a shooting "
                      "phase's weapon selections A %.3f / B %.3f\n",
                      ratio(t.shoot_targets[0], t.shoots[0]), ratio(t.shoot_targets[1], t.shoots[1]),
                      ratio(t.top_share_sum[0], t.shooting_phases[0]), ratio(t.top_share_sum[1], t.shooting_phases[1]));
        out += buf;
        std::snprintf(buf, sizeof buf,
                      "contact (M78), per game: units never within 12\" of an enemy unit A %.2f of %.2f / B %.2f of "
                      "%.2f; first engagement round A %.2f (%d games without) / B %.2f (%d games without)\n",
                      t.never_within_12[0] / n, t.units[0] / n, t.never_within_12[1] / n, t.units[1] / n,
                      ratio(t.first_engagement_round[0], r.engaged_games[0]),
                      static_cast<int>(r.games.size()) - r.engaged_games[0],
                      ratio(t.first_engagement_round[1], r.engaged_games[1]),
                      static_cast<int>(r.games.size()) - r.engaged_games[1]);
        out += buf;
        std::snprintf(buf, sizeof buf,
                      "idle unit-turns (M156), per game: A %.2f of %.2f (%.1f%%) / B %.2f of %.2f (%.1f%%)\n",
                      t.idle_unit_turns[0] / n, t.unit_turns[0] / n, 100.0 * ratio(t.idle_unit_turns[0], t.unit_turns[0]),
                      t.idle_unit_turns[1] / n, t.unit_turns[1] / n, 100.0 * ratio(t.idle_unit_turns[1], t.unit_turns[1]));
        out += buf;
        std::snprintf(buf, sizeof buf,
                      "units in a line at their turn's end (D-194), per game: A %.2f of %.2f (%.1f%%) / B %.2f of %.2f "
                      "(%.1f%%)\n",
                      t.line_unit_turns[0] / n, t.shaped_unit_turns[0] / n,
                      100.0 * ratio(t.line_unit_turns[0], t.shaped_unit_turns[0]), t.line_unit_turns[1] / n,
                      t.shaped_unit_turns[1] / n, 100.0 * ratio(t.line_unit_turns[1], t.shaped_unit_turns[1]));
        out += buf;
        std::snprintf(buf, sizeof buf,
                      "largest melee (M87), per game: the most units in one connected group of engagements at a Fight "
                      "phase's start %.2f, as a share of the units on the battlefield %.3f\n",
                      t.largest_cluster / n, t.largest_cluster_share / n);
        out += buf;
        if (!scenario.terrain.empty()) {  // M88 (D-087-D-089)
            std::snprintf(buf, sizeof buf,
                          "terrain (M88): ranged weapon selections with the benefit of cover A %d of %d (%.1f%%) / B %d "
                          "of %d (%.1f%%); enemy units in range refused per game for Hidden A %.2f / B %.2f, for "
                          "obscuring or dense terrain A %.2f / B %.2f\n",
                          t.covered_selections[0], t.ranged_selections[0],
                          100.0 * ratio(t.covered_selections[0], t.ranged_selections[0]), t.covered_selections[1],
                          t.ranged_selections[1], 100.0 * ratio(t.covered_selections[1], t.ranged_selections[1]),
                          t.refused_hidden[0] / n, t.refused_hidden[1] / n, t.refused_terrain[0] / n,
                          t.refused_terrain[1] / n);
            out += buf;
            // M89 (D-090): the same counts by the target's side (the enemy's selections into its units).
            std::snprintf(buf, sizeof buf,
                          "cover (M89), by target side: enemy ranged weapon selections into cover A %d of %d (%.1f%%) / "
                          "B %d of %d (%.1f%%); its units refused to an enemy shooter per game for Hidden A %.2f / B "
                          "%.2f, for obscuring or dense terrain A %.2f / B %.2f\n",
                          t.covered_selections[1], t.ranged_selections[1],
                          100.0 * ratio(t.covered_selections[1], t.ranged_selections[1]), t.covered_selections[0],
                          t.ranged_selections[0], 100.0 * ratio(t.covered_selections[0], t.ranged_selections[0]),
                          t.refused_hidden[1] / n, t.refused_hidden[0] / n, t.refused_terrain[1] / n,
                          t.refused_terrain[0] / n);
            out += buf;
            // M91 (D-092): units hidden and able to shoot when the bot ended a Shoot step.
            std::snprintf(buf, sizeof buf, "holds of fire a game (M91), hidden units that could shoot when the step ended: "
                          "A %.2f, B %.2f\n",
                          r.holds_of_fire[0] / n, r.holds_of_fire[1] / n);
            out += buf;
        }
    }
    std::string coherency;  // M43: which games lost models to coherency (for --trace)
    for (const GameRecord& g : r.games) {
        if (g.coherency_removed[0] + g.coherency_removed[1] > 0) coherency += " " + std::to_string(g.seed);
    }
    if (!coherency.empty()) out += "coherency removals in seeds:" + coherency + "\n";
    std::string reverted;  // M44: which games had a UnitMoveReverted (for --trace)
    for (const GameRecord& g : r.games) {
        if (g.reverted > 0) reverted += " " + std::to_string(g.seed);
    }
    if (!reverted.empty()) out += "UnitMoveReverted in seeds:" + reverted + "\n";
    for (const GameRecord& g : r.games) {
        if (g.problems.empty()) continue;
        out += "  seed " + std::to_string(g.seed) + ": " + g.problems.front() + "\n";
    }
    return out;
}

}  // namespace wh40k::ai
